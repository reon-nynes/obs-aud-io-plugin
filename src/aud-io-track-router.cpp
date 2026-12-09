#include "aud-io-track-router.hpp"
#include "aud-io-common.hpp"

#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <algorithm>

namespace obs_aud_io {

TrackRouter &TrackRouter::instance() {
    static TrackRouter router;
    return router;
}

TrackRouter::TrackRouter() {
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        slots_[i].mix_idx = i;
        slots_[i].requested_name = "obs_track_" + std::to_string(i + 1);
    }
}

void TrackRouter::raw_audio_callback(void *param, size_t /*mix_idx*/, struct audio_data *data) {
    auto *slot = static_cast<TrackSlot *>(param);
    if (!slot || !slot->sender || !data || !data->data[0] || data->frames == 0)
        return;

    // OBS already converted planar float -> interleaved AUDIO_FORMAT_FLOAT via audio_convert_info.
    const uint32_t frame_bytes = slot->channels * sizeof(float);
    const uint8_t *base = data->data[0];
    uint32_t offset = 0;

    while (offset < data->frames) {
        const uint32_t chunk = std::min<uint32_t>(data->frames - offset, kMaxAudIoFrames);
        aud_io_sender_write(
            slot->sender,
            base + static_cast<size_t>(offset) * frame_bytes,
            static_cast<uint64_t>(chunk) * frame_bytes,
            chunk);
        offset += chunk;
    }
}

void TrackRouter::stop_slot_unlocked(TrackSlot &slot) {
    // Always detach the OBS audio callback BEFORE closing aud_io_sender.
    if (slot.callback_attached) {
        obs_remove_raw_audio_callback(slot.mix_idx, raw_audio_callback, &slot);
        slot.callback_attached = false;
    }
    if (slot.sender) {
        LocalSenderRegistry::instance().remove(slot.assigned_name);
        aud_io_sender_close(slot.sender);
        slot.sender = nullptr;
        slot.assigned_name.clear();
    }
}

void TrackRouter::start_slot_unlocked(TrackSlot &slot) {
    stop_slot_unlocked(slot);

    const audio_output_info *aoi = audio_output_get_info(obs_get_audio());
    if (!aoi) {
        blog(LOG_WARNING, "[obs-aud-io] OBS audio engine not ready; cannot start track %zu",
             slot.mix_idx + 1);
        return;
    }

    const uint32_t channels = static_cast<uint32_t>(get_audio_channels(aoi->speakers));
    if (channels == 0)
        return;

    const std::string fallback = "obs_track_" + std::to_string(slot.mix_idx + 1);
    const std::string sanitized = sanitize_stream_name(slot.requested_name, fallback);
    slot.requested_name = sanitized;
    slot.channels = channels;

    aud_io_format fmt{};
    fmt.sample_rate = aoi->samples_per_sec;
    fmt.channels = channels;
    fmt.sample_type = AUD_IO_F32;
    fmt.valid_bits = 0;

    if (aud_io_sender_open(sanitized.c_str(), &fmt, &slot.sender) != AUD_IO_OK) {
        blog(LOG_ERROR, "[obs-aud-io] Failed to open track %zu sender '%s': %s",
             slot.mix_idx + 1, sanitized.c_str(), aud_io_last_error());
        slot.sender = nullptr;
        return;
    }

    aud_io_source info{};
    if (aud_io_sender_info(slot.sender, &info) == AUD_IO_OK) {
        slot.assigned_name = info.name;
    } else {
        slot.assigned_name = sanitized;
    }

    const std::string alias = "OBS Track " + std::to_string(slot.mix_idx + 1);
    aud_io_sender_set_alias(slot.sender, alias.c_str());

    LocalSenderRegistry::instance().add(slot.assigned_name);

    audio_convert_info conv{};
    conv.samples_per_sec = aoi->samples_per_sec;
    conv.format = AUDIO_FORMAT_FLOAT; // interleaved F32 directly matching aud-io
    conv.speakers = aoi->speakers;

    obs_add_raw_audio_callback(slot.mix_idx, &conv, raw_audio_callback, &slot);
    slot.callback_attached = true;

    blog(LOG_INFO, "[obs-aud-io] Track %zu routing active on '%s' (%u Hz, %u ch)",
         slot.mix_idx + 1, slot.assigned_name.c_str(), aoi->samples_per_sec, channels);
}

void TrackRouter::load_and_apply() {
    std::lock_guard<std::mutex> lock(mutex_);

    char *path = obs_module_config_path("tracks.json");
    if (path) {
        obs_data_t *root = obs_data_create_from_json_file(path);
        bfree(path);

        if (root) {
            for (size_t i = 0; i < kNumObsTracks; ++i) {
                const std::string en_key = "track_" + std::to_string(i + 1) + "_enabled";
                const std::string nm_key = "track_" + std::to_string(i + 1) + "_name";
                slots_[i].enabled = obs_data_get_bool(root, en_key.c_str());
                const char *saved_name = obs_data_get_string(root, nm_key.c_str());
                if (saved_name && saved_name[0] != '\0')
                    slots_[i].requested_name = saved_name;
            }
            obs_data_release(root);
        }
    }

    for (auto &slot : slots_) {
        if (slot.enabled)
            start_slot_unlocked(slot);
        else
            stop_slot_unlocked(slot);
    }
}

void TrackRouter::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto &slot : slots_)
        stop_slot_unlocked(slot);
}

std::array<TrackConfig, kNumObsTracks> TrackRouter::get_configs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::array<TrackConfig, kNumObsTracks> out{};
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        out[i].enabled = slots_[i].enabled;
        out[i].requested_name = slots_[i].requested_name;
        out[i].assigned_name = slots_[i].assigned_name;
    }
    return out;
}

void TrackRouter::apply_and_save(const std::array<TrackConfig, kNumObsTracks> &configs) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        slots_[i].enabled = configs[i].enabled;
        slots_[i].requested_name = sanitize_stream_name(
            configs[i].requested_name, "obs_track_" + std::to_string(i + 1));

        if (slots_[i].enabled)
            start_slot_unlocked(slots_[i]);
        else
            stop_slot_unlocked(slots_[i]);
    }
    save_config_unlocked();
}

void TrackRouter::save_config_unlocked() const {
    char *dir = obs_module_config_path("");
    if (dir) {
        os_mkdirs(dir);
        bfree(dir);
    }

    char *path = obs_module_config_path("tracks.json");
    if (!path)
        return;

    obs_data_t *root = obs_data_create();
    for (size_t i = 0; i < kNumObsTracks; ++i) {
        const std::string en_key = "track_" + std::to_string(i + 1) + "_enabled";
        const std::string nm_key = "track_" + std::to_string(i + 1) + "_name";
        obs_data_set_bool(root, en_key.c_str(), slots_[i].enabled);
        obs_data_set_string(root, nm_key.c_str(), slots_[i].requested_name.c_str());
    }

    obs_data_save_json_safe(root, path, "tmp", "bak");
    obs_data_release(root);
    bfree(path);
}

} // namespace obs_aud_io
