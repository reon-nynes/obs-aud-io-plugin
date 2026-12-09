#pragma once

#include <aud_io.h>
#include <media-io/audio-io.h>
#include <obs-module.h>

#include <cctype>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_set>

namespace obs_aud_io {

// Maximum frames per aud-io call (defined by aud_io.h contract).
inline constexpr uint32_t kMaxAudIoFrames = 8192;

// Maps a channel count to an OBS speaker_layout.
inline enum speaker_layout speakers_from_channels(uint32_t channels) noexcept {
    switch (channels) {
    case 1:
        return SPEAKERS_MONO;
    case 2:
        return SPEAKERS_STEREO;
    case 3:
        return SPEAKERS_2POINT1;
    case 4:
        return SPEAKERS_4POINT0;
    case 5:
        return SPEAKERS_4POINT1;
    case 6:
        return SPEAKERS_5POINT1;
    case 8:
        return SPEAKERS_7POINT1;
    default:
        return SPEAKERS_UNKNOWN;
    }
}

// Maps an aud_io_sample_type to an interleaved OBS audio_format.
// Returns AUDIO_FORMAT_UNKNOWN for sample types OBS cannot ingest directly
// (S8, S24, S64, F64) so callers know to fall back to fixed AUD_IO_F32.
inline enum audio_format obs_format_from_aud_io(uint32_t sample_type) noexcept {
    switch (sample_type) {
    case AUD_IO_U8:
        return AUDIO_FORMAT_U8BIT;
    case AUD_IO_S16:
        return AUDIO_FORMAT_16BIT;
    case AUD_IO_S32:
        return AUDIO_FORMAT_32BIT;
    case AUD_IO_F32:
        return AUDIO_FORMAT_FLOAT;
    default:
        return AUDIO_FORMAT_UNKNOWN;
    }
}

// Sanitizes any UTF-8/ASCII string into a valid aud-io name matching:
//   ^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$
inline std::string sanitize_stream_name(const std::string &raw,
                                        const std::string &fallback = "obs_audio") {
    std::string out;
    out.reserve(64);

    for (unsigned char ch : raw) {
        if (out.size() >= 64)
            break;
        if (std::isalnum(ch) || ch == '_' || ch == '-') {
            out.push_back(static_cast<char>(ch));
        } else if (ch == ' ' || ch == '.' || ch == '/' || ch == '\\' || ch == ':') {
            if (!out.empty() && out.back() != '_')
                out.push_back('_');
        }
    }

    // Strip leading non-alphanumeric characters.
    while (!out.empty() && !std::isalnum(static_cast<unsigned char>(out.front())))
        out.erase(out.begin());

    // Trim trailing underscores/hyphens for tidiness.
    while (!out.empty() && (out.back() == '_' || out.back() == '-'))
        out.pop_back();

    if (out.empty())
        out = fallback;

    if (out.size() > 64)
        out.resize(64);

    return out;
}

// Tracks all aud-io sender names currently owned by this OBS process so the
// Input Source can warn or filter them out to prevent accidental feedback loops.
class LocalSenderRegistry {
public:
    static LocalSenderRegistry &instance() {
        static LocalSenderRegistry reg;
        return reg;
    }

    void add(const std::string &name) {
        if (name.empty())
            return;
        std::lock_guard<std::mutex> lock(mutex_);
        names_.insert(name);
    }

    void remove(const std::string &name) {
        if (name.empty())
            return;
        std::lock_guard<std::mutex> lock(mutex_);
        names_.erase(name);
    }

    bool contains(const std::string &name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return names_.find(name) != names_.end();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_set<std::string> names_;
};

// Registration entry points defined in their respective translation units.
void register_aud_io_source();
void register_aud_io_filter();

} // namespace obs_aud_io
