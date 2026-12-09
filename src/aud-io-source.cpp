#include "aud-io-common.hpp"

#include <aud_io.h>
#include <obs-module.h>
#include <util/platform.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace obs_aud_io {
namespace {

constexpr const char *kPropStream = "stream_name";
constexpr const char *kPropRefresh = "refresh_streams";
constexpr const char *kPropNativeMode = "native_mode";
constexpr const char *kPropShowOwn = "show_own_senders";

constexpr uint64_t kTickNs = 10'000'000ULL; // 10 ms pull cadence

// Lightweight alias cache updated by aud_io_watch_source_aliases so the
// properties UI can display UTF-8 aliases alongside ASCII stream names.
class AliasCache {
public:
    static AliasCache &instance() {
        static AliasCache cache;
        return cache;
    }

    std::unordered_map<std::string, std::string> snapshot() {
        ensure_started();
        std::lock_guard<std::mutex> lock(mutex_);
        return aliases_;
    }

    ~AliasCache() {
        if (watch_) {
            aud_io_watch_close(watch_);
            watch_ = nullptr;
        }
    }

private:
    static void on_aliases_changed(void *user, const aud_io_source_alias *items, uint32_t count) {
        auto *self = static_cast<AliasCache *>(user);
        std::unordered_map<std::string, std::string> next;
        next.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            if (items[i].alias[0] != '\0')
                next.emplace(items[i].name, items[i].alias);
        }
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->aliases_ = std::move(next);
    }

    void ensure_started() {
        std::lock_guard<std::mutex> lock(start_mutex_);
        if (watch_)
            return;
        aud_io_watch_source_aliases(on_aliases_changed, this, &watch_);
    }

    std::mutex start_mutex_;
    std::mutex mutex_;
    aud_io_watch *watch_ = nullptr;
    std::unordered_map<std::string, std::string> aliases_;
};

struct AudIoSourceContext {
    obs_source_t *source = nullptr;

    std::mutex control_mutex;
    aud_io_receiver *receiver = nullptr;
    std::string stream_name;
    bool native_mode = false;
    bool show_own_senders = false;

    uint32_t fixed_sample_rate = 48000;
    uint32_t fixed_channels = 2;

    std::atomic<bool> running{false};
    std::thread worker;
};

void populate_stream_list(obs_property_t *list, bool show_own, const std::string &current_name) {
    obs_property_list_clear(list);
    obs_property_list_add_string(list, obs_module_text("AudIo.Source.NoneSelected"), "");

    aud_io_source *sources = nullptr;
    uint32_t count = 0;
    bool current_found = current_name.empty();

    if (aud_io_list_sources(&sources, &count) == AUD_IO_OK) {
        const auto aliases = AliasCache::instance().snapshot();

        for (uint32_t i = 0; i < count; ++i) {
            const std::string name(sources[i].name);
            const bool is_own = LocalSenderRegistry::instance().contains(name);
            if (is_own && !show_own && name != current_name)
                continue;

            std::string label = name;
            if (auto it = aliases.find(name); it != aliases.end() && !it->second.empty()) {
                label = it->second + " (" + name + ")";
            }
            if (is_own) {
                label += " [OBS - Feedback Risk]";
            }

            obs_property_list_add_string(list, label.c_str(), name.c_str());
            if (name == current_name)
                current_found = true;
        }
        aud_io_free_sources(sources);
    }

    if (!current_found) {
        const std::string offline_label = current_name + " (waiting...)";
        obs_property_list_add_string(list, offline_label.c_str(), current_name.c_str());
    }
}

void stop_worker(AudIoSourceContext *ctx) {
    ctx->running.store(false, std::memory_order_release);
    if (ctx->worker.joinable())
        ctx->worker.join();
}

void close_receiver_unlocked(AudIoSourceContext *ctx) {
    if (ctx->receiver) {
        aud_io_receiver_close(ctx->receiver);
        ctx->receiver = nullptr;
    }
}

void worker_loop(AudIoSourceContext *ctx) {
    // Buffer sized for worst-case 8192 frames * 8 channels * 8 bytes (F64) = 512 KiB.
    std::vector<uint8_t> pcm_buf(static_cast<size_t>(kMaxAudIoFrames) * 8 * sizeof(double));
    uint64_t next_wake = os_gettime_ns();

    while (ctx->running.load(std::memory_order_acquire)) {
        next_wake += kTickNs;
        os_sleepto_ns_fast(next_wake);

        if (!ctx->running.load(std::memory_order_acquire))
            break;

        aud_io_receiver *rx = ctx->receiver;
        if (!rx)
            continue;

        const bool native = ctx->native_mode;
        uint32_t req_frames = 0;
        uint64_t req_bytes = 0;

        if (native) {
            req_frames = kMaxAudIoFrames;
            req_bytes = pcm_buf.size();
        } else {
            // Pull ~10 ms of audio per tick in fixed F32 mode.
            req_frames = std::clamp<uint32_t>(ctx->fixed_sample_rate / 100, 64, kMaxAudIoFrames);
            req_bytes = static_cast<uint64_t>(req_frames) * ctx->fixed_channels * sizeof(float);
            if (req_bytes > pcm_buf.size())
                pcm_buf.resize(static_cast<size_t>(req_bytes));
        }

        const aud_io_read_result res = aud_io_receiver_read(rx, pcm_buf.data(), req_bytes, req_frames);

        if ((res.flags & AUD_IO_WAITING) || res.frames == 0)
            continue;

        const enum audio_format obs_fmt = obs_format_from_aud_io(res.format.sample_type);
        const enum speaker_layout speakers = speakers_from_channels(res.format.channels);
        if (obs_fmt == AUDIO_FORMAT_UNKNOWN || speakers == SPEAKERS_UNKNOWN ||
            res.format.sample_rate == 0) {
            continue;
        }

        obs_source_audio out{};
        out.data[0] = pcm_buf.data();
        out.frames = res.frames;
        out.speakers = speakers;
        out.format = obs_fmt;
        out.samples_per_sec = res.format.sample_rate;
        out.timestamp = os_gettime_ns();
        obs_source_output_audio(ctx->source, &out);
    }
}

void reconfigure_receiver(AudIoSourceContext *ctx, const std::string &new_stream, bool new_native) {
    std::lock_guard<std::mutex> lock(ctx->control_mutex);

    const bool mode_changed = (new_native != ctx->native_mode);
    const bool name_changed = (new_stream != ctx->stream_name);

    // If only the stream name changed and a receiver is already running in the
    // same mode, aud_io_receiver_set_source can switch live without stopping
    // the worker thread.
    if (!mode_changed && name_changed && ctx->receiver && !new_stream.empty()) {
        if (aud_io_receiver_set_source(ctx->receiver, new_stream.c_str()) == AUD_IO_OK) {
            ctx->stream_name = new_stream;
            blog(LOG_INFO, "[obs-aud-io] Input switched live to '%s'", new_stream.c_str());
            return;
        }
        blog(LOG_WARNING, "[obs-aud-io] Live switch to '%s' failed: %s",
             new_stream.c_str(), aud_io_last_error());
    }

    // Otherwise, stop worker cleanly before closing/reopening receiver.
    stop_worker(ctx);
    close_receiver_unlocked(ctx);

    ctx->stream_name = new_stream;
    ctx->native_mode = new_native;

    if (new_stream.empty())
        return;

    const audio_output_info *aoi = audio_output_get_info(obs_get_audio());
    ctx->fixed_sample_rate = aoi ? aoi->samples_per_sec : 48000;
    ctx->fixed_channels = aoi ? static_cast<uint32_t>(get_audio_channels(aoi->speakers)) : 2;
    if (ctx->fixed_channels == 0)
        ctx->fixed_channels = 2;

    aud_io_format fixed_fmt{};
    fixed_fmt.sample_rate = ctx->fixed_sample_rate;
    fixed_fmt.channels = ctx->fixed_channels;
    fixed_fmt.sample_type = AUD_IO_F32;
    fixed_fmt.valid_bits = 0;

    const aud_io_format *fmt_ptr = new_native ? nullptr : &fixed_fmt;
    const int status = aud_io_receiver_open(new_stream.c_str(), fmt_ptr, &ctx->receiver);
    if (status != AUD_IO_OK) {
        blog(LOG_ERROR, "[obs-aud-io] Failed to open receiver for '%s': %s",
             new_stream.c_str(), aud_io_last_error());
        ctx->receiver = nullptr;
        return;
    }

    ctx->running.store(true, std::memory_order_release);
    ctx->worker = std::thread(worker_loop, ctx);
    blog(LOG_INFO, "[obs-aud-io] Input receiving from '%s' (%s mode)",
         new_stream.c_str(), new_native ? "native" : "fixed F32");
}

const char *source_get_name(void *) {
    return obs_module_text("AudIo.Source.Name");
}

void source_get_defaults(obs_data_t *settings) {
    obs_data_set_default_string(settings, kPropStream, "");
    obs_data_set_default_bool(settings, kPropNativeMode, false);
    obs_data_set_default_bool(settings, kPropShowOwn, false);
}

void source_update(void *data, obs_data_t *settings) {
    auto *ctx = static_cast<AudIoSourceContext *>(data);
    const std::string stream = obs_data_get_string(settings, kPropStream);
    const bool native = obs_data_get_bool(settings, kPropNativeMode);
    ctx->show_own_senders = obs_data_get_bool(settings, kPropShowOwn);

    reconfigure_receiver(ctx, stream, native);
}

void *source_create(obs_data_t *settings, obs_source_t *source) {
    auto *ctx = new AudIoSourceContext();
    ctx->source = source;
    source_update(ctx, settings);
    return ctx;
}

void source_destroy(void *data) {
    auto *ctx = static_cast<AudIoSourceContext *>(data);
    {
        std::lock_guard<std::mutex> lock(ctx->control_mutex);
        stop_worker(ctx);
        close_receiver_unlocked(ctx);
    }
    delete ctx;
}

bool on_refresh_clicked(obs_properties_t *props, obs_property_t *, void *data) {
    auto *ctx = static_cast<AudIoSourceContext *>(data);
    obs_property_t *list = obs_properties_get(props, kPropStream);
    populate_stream_list(list, ctx->show_own_senders, ctx->stream_name);
    return true;
}

bool on_show_own_modified(obs_properties_t *props, obs_property_t *, obs_data_t *settings) {
    obs_property_t *list = obs_properties_get(props, kPropStream);
    const bool show_own = obs_data_get_bool(settings, kPropShowOwn);
    const std::string current = obs_data_get_string(settings, kPropStream);
    populate_stream_list(list, show_own, current);
    return true;
}

obs_properties_t *source_get_properties(void *data) {
    auto *ctx = static_cast<AudIoSourceContext *>(data);
    obs_properties_t *props = obs_properties_create();

    obs_property_t *list = obs_properties_add_list(
        props, kPropStream, obs_module_text("AudIo.Source.Stream"),
        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    populate_stream_list(list, ctx->show_own_senders, ctx->stream_name);

    obs_properties_add_button(props, kPropRefresh, obs_module_text("AudIo.Source.Refresh"),
                              on_refresh_clicked);

    obs_properties_add_bool(props, kPropNativeMode, obs_module_text("AudIo.Source.NativeMode"));

    obs_property_t *own = obs_properties_add_bool(
        props, kPropShowOwn, obs_module_text("AudIo.Source.ShowOwnSenders"));
    obs_property_set_modified_callback(own, on_show_own_modified);

    return props;
}

} // namespace

void register_aud_io_source() {
    obs_source_info info{};
    info.id = "aud_io_audio_input";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = source_get_name;
    info.create = source_create;
    info.destroy = source_destroy;
    info.get_defaults = source_get_defaults;
    info.get_properties = source_get_properties;
    info.update = source_update;
    info.icon_type = OBS_ICON_TYPE_AUDIO_INPUT;
    obs_register_source(&info);
}

} // namespace obs_aud_io
