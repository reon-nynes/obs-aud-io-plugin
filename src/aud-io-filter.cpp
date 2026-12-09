#include "aud-io-common.hpp"

#include <aud_io.h>
#include <obs-module.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace obs_aud_io {
namespace {

constexpr const char *kPropStreamName = "stream_name";
constexpr const char *kPropAssignedName = "assigned_name";
constexpr const char *kPropAlias = "display_alias";
constexpr const char *kPropMutePassthrough = "mute_passthrough";

struct AudIoFilterContext {
    obs_source_t *context = nullptr;

    std::mutex control_mutex;
    aud_io_sender *sender = nullptr;
    std::string requested_name;
    std::string assigned_name;
    std::string alias;

    uint32_t sample_rate = 48000;
    uint32_t channels = 2;

    // Pre-allocated interleaved scratch buffer (audio thread only, zero allocations).
    std::vector<float> interleaved_buf;

    // Wait-free audio-thread gate so control-thread close/reopen strictly
    // obeys aud_io.h's rule: "Do not close a handle until its audio calls have stopped."
    std::atomic<bool> paused{true};
    std::atomic<uint32_t> in_flight{0};
    std::atomic<bool> mute_passthrough{false};
};

void pause_audio_gate(AudIoFilterContext *ctx) {
    ctx->paused.store(true, std::memory_order_release);
    while (ctx->in_flight.load(std::memory_order_acquire) != 0) {
        std::this_thread::yield();
    }
}

void close_sender_unlocked(AudIoFilterContext *ctx) {
    pause_audio_gate(ctx);
    if (ctx->sender) {
        LocalSenderRegistry::instance().remove(ctx->assigned_name);
        aud_io_sender_close(ctx->sender);
        ctx->sender = nullptr;
        ctx->assigned_name.clear();
    }
}

void reopen_sender(AudIoFilterContext *ctx, const std::string &raw_name,
                   const std::string &new_alias) {
    std::lock_guard<std::mutex> lock(ctx->control_mutex);

    const audio_output_info *aoi = audio_output_get_info(obs_get_audio());
    const uint32_t rate = aoi ? aoi->samples_per_sec : 48000;
    uint32_t ch = aoi ? static_cast<uint32_t>(get_audio_channels(aoi->speakers)) : 2;
    if (ch == 0)
        ch = 2;

    // Build fallback name from parent OBS source if available.
    std::string fallback = "obs_source";
    if (obs_source_t *parent = obs_filter_get_parent(ctx->context)) {
        if (const char *pname = obs_source_get_name(parent); pname && pname[0])
            fallback = sanitize_stream_name(std::string("obs_") + pname, "obs_source");
    }

    const std::string sanitized = sanitize_stream_name(raw_name, fallback);

    // Fast path: only the alias changed on an already-open sender.
    if (ctx->sender && sanitized == ctx->requested_name &&
        rate == ctx->sample_rate && ch == ctx->channels) {
        if (new_alias != ctx->alias) {
            aud_io_sender_set_alias(ctx->sender, new_alias.empty() ? nullptr : new_alias.c_str());
            ctx->alias = new_alias;
        }
        return;
    }

    close_sender_unlocked(ctx);

    ctx->sample_rate = rate;
    ctx->channels = ch;
    ctx->requested_name = sanitized;
    ctx->alias = new_alias;
    ctx->interleaved_buf.resize(static_cast<size_t>(kMaxAudIoFrames) * ch);

    aud_io_format fmt{};
    fmt.sample_rate = rate;
    fmt.channels = ch;
    fmt.sample_type = AUD_IO_F32;
    fmt.valid_bits = 0;

    if (aud_io_sender_open(sanitized.c_str(), &fmt, &ctx->sender) != AUD_IO_OK) {
        blog(LOG_ERROR, "[obs-aud-io] Filter failed to open sender '%s': %s",
             sanitized.c_str(), aud_io_last_error());
        ctx->sender = nullptr;
        return;
    }

    aud_io_source info{};
    if (aud_io_sender_info(ctx->sender, &info) == AUD_IO_OK) {
        ctx->assigned_name = info.name;
    } else {
        ctx->assigned_name = sanitized;
    }

    std::string effective_alias = new_alias;
    if (effective_alias.empty()) {
        if (obs_source_t *parent = obs_filter_get_parent(ctx->context)) {
            if (const char *pname = obs_source_get_name(parent); pname && pname[0])
                effective_alias = std::string("OBS: ") + pname;
        }
    }
    if (!effective_alias.empty()) {
        aud_io_sender_set_alias(ctx->sender, effective_alias.c_str());
    }

    LocalSenderRegistry::instance().add(ctx->assigned_name);
    ctx->paused.store(false, std::memory_order_release);

    blog(LOG_INFO, "[obs-aud-io] Filter sending on '%s' (%u Hz, %u ch)",
         ctx->assigned_name.c_str(), rate, ch);
}

const char *filter_get_name(void *) {
    return obs_module_text("AudIo.Filter.Name");
}

void filter_get_defaults(obs_data_t *settings) {
    obs_data_set_default_string(settings, kPropStreamName, "obs_source");
    obs_data_set_default_string(settings, kPropAlias, "");
    obs_data_set_default_bool(settings, kPropMutePassthrough, false);
}

void filter_update(void *data, obs_data_t *settings) {
    auto *ctx = static_cast<AudIoFilterContext *>(data);
    ctx->mute_passthrough.store(obs_data_get_bool(settings, kPropMutePassthrough),
                                std::memory_order_relaxed);

    const std::string name = obs_data_get_string(settings, kPropStreamName);
    const std::string alias = obs_data_get_string(settings, kPropAlias);
    reopen_sender(ctx, name, alias);

    obs_data_set_string(settings, kPropAssignedName, ctx->assigned_name.c_str());
}

void *filter_create(obs_data_t *settings, obs_source_t *context) {
    auto *ctx = new AudIoFilterContext();
    ctx->context = context;
    filter_update(ctx, settings);
    return ctx;
}

void filter_destroy(void *data) {
    auto *ctx = static_cast<AudIoFilterContext *>(data);
    {
        std::lock_guard<std::mutex> lock(ctx->control_mutex);
        close_sender_unlocked(ctx);
    }
    delete ctx;
}

struct obs_audio_data *filter_audio(void *data, struct obs_audio_data *audio) {
    auto *ctx = static_cast<AudIoFilterContext *>(data);
    if (!audio || audio->frames == 0)
        return audio;

    // Wait-free entry gate for the OBS audio thread.
    if (ctx->paused.load(std::memory_order_acquire))
        return audio;

    ctx->in_flight.fetch_add(1, std::memory_order_acq_rel);
    if (!ctx->paused.load(std::memory_order_acquire) && ctx->sender) {
        const uint32_t channels = ctx->channels;
        uint32_t offset = 0;

        // Chunk in <= 8192-frame blocks to strictly honor aud_io_sender_write's limit.
        while (offset < audio->frames) {
            const uint32_t chunk = std::min<uint32_t>(audio->frames - offset, kMaxAudIoFrames);
            float *dst = ctx->interleaved_buf.data();

            for (uint32_t f = 0; f < chunk; ++f) {
                for (uint32_t c = 0; c < channels; ++c) {
                    const auto *plane = reinterpret_cast<const float *>(audio->data[c]);
                    dst[f * channels + c] = plane ? plane[offset + f] : 0.0f;
                }
            }

            aud_io_sender_write(
                ctx->sender,
                dst,
                static_cast<uint64_t>(chunk) * channels * sizeof(float),
                chunk);

            offset += chunk;
        }
    }
    ctx->in_flight.fetch_sub(1, std::memory_order_release);

    return ctx->mute_passthrough.load(std::memory_order_relaxed) ? nullptr : audio;
}

obs_properties_t *filter_get_properties(void *) {
    obs_properties_t *props = obs_properties_create();

    obs_properties_add_text(props, kPropStreamName, obs_module_text("AudIo.Filter.StreamName"),
                            OBS_TEXT_DEFAULT);

    obs_property_t *assigned = obs_properties_add_text(
        props, kPropAssignedName, obs_module_text("AudIo.Filter.AssignedName"), OBS_TEXT_DEFAULT);
    obs_property_set_enabled(assigned, false);

    obs_properties_add_text(props, kPropAlias, obs_module_text("AudIo.Filter.Alias"),
                            OBS_TEXT_DEFAULT);

    obs_properties_add_bool(props, kPropMutePassthrough,
                            obs_module_text("AudIo.Filter.MutePassthrough"));

    return props;
}

} // namespace

void register_aud_io_filter() {
    obs_source_info info{};
    info.id = "aud_io_audio_filter";
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = filter_get_name;
    info.create = filter_create;
    info.destroy = filter_destroy;
    info.get_defaults = filter_get_defaults;
    info.get_properties = filter_get_properties;
    info.update = filter_update;
    info.filter_audio = filter_audio;
    obs_register_source(&info);
}

} // namespace obs_aud_io
