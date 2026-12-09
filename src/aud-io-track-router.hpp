#pragma once

#include <aud_io.h>
#include <media-io/audio-io.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace obs_aud_io {

inline constexpr size_t kNumObsTracks = 6; // OBS Tracks 1..6 (mix_idx 0..5)

struct TrackConfig {
    bool enabled = false;
    std::string requested_name;
    std::string assigned_name; // read-only status populated when active
};

// Manages obs_add_raw_audio_callback() -> aud_io_sender_write() for OBS Tracks 1-6.
class TrackRouter {
public:
    static TrackRouter &instance();

    void load_and_apply();
    void shutdown();

    std::array<TrackConfig, kNumObsTracks> get_configs() const;
    void apply_and_save(const std::array<TrackConfig, kNumObsTracks> &configs);

private:
    struct TrackSlot {
        size_t mix_idx = 0;
        bool enabled = false;
        bool callback_attached = false;
        std::string requested_name;
        std::string assigned_name;
        aud_io_sender *sender = nullptr;
        uint32_t channels = 2;
    };

    TrackRouter();

    static void raw_audio_callback(void *param, size_t mix_idx, struct audio_data *data);

    void stop_slot_unlocked(TrackSlot &slot);
    void start_slot_unlocked(TrackSlot &slot);
    void save_config_unlocked() const;

    mutable std::mutex mutex_;
    std::array<TrackSlot, kNumObsTracks> slots_{};
};

} // namespace obs_aud_io
