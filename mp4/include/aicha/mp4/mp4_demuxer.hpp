#pragma once

// MP4 (ISO/IEC 14496-12) demuxer for AICHA ENGINE cinematic playback.
// Parses the container from memory and exposes per-track sample tables.
// Decoding is not done here: encoded samples are handed to a decoder (MediaCodec on Android).
// All box sizes and table entries come from untrusted input and are bounds-checked.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aicha::mp4 {

struct DemuxLimits {
    size_t max_file_bytes = 512u * 1024u * 1024u;
    size_t max_tracks = 8;
    size_t max_samples_per_track = 1u << 22;     // ~4M samples
    size_t max_sample_bytes = 16u * 1024u * 1024u;
    uint32_t max_box_depth = 16;
};

enum class TrackKind : uint8_t { Unknown, Video, Audio };

struct Sample {
    uint64_t file_offset = 0;   // absolute offset of encoded data
    uint32_t size = 0;          // encoded size in bytes
    int64_t dts = 0;            // decode timestamp in track timescale units
    int64_t pts = 0;            // presentation timestamp in track timescale units
    uint32_t duration = 0;      // in track timescale units
    bool is_sync = true;        // keyframe (true when stss is absent)
};

struct Track {
    uint32_t track_id = 0;
    TrackKind kind = TrackKind::Unknown;
    std::string codec;          // fourcc of the sample entry, e.g. "avc1", "mp4a"
    uint32_t timescale = 0;
    uint64_t duration = 0;      // in track timescale units
    uint32_t width = 0;         // video only
    uint32_t height = 0;        // video only
    std::vector<uint8_t> codec_config;  // avcC body (H.264) or esds body (AAC)
    std::vector<Sample> samples;

    [[nodiscard]] double duration_seconds() const {
        return timescale ? static_cast<double>(duration) / timescale : 0.0;
    }
};

struct DemuxResult {
    bool ok = false;
    std::string error;          // empty when ok
    uint64_t movie_timescale = 0;
    uint64_t movie_duration = 0;
    std::vector<Track> tracks;

    [[nodiscard]] const Track* first_video() const {
        for (const Track& t : tracks) if (t.kind == TrackKind::Video) return &t;
        return nullptr;
    }
};

class Mp4Demuxer {
public:
    explicit Mp4Demuxer(DemuxLimits limits = {}) : limits_(limits) {}

    // Parses a complete MP4 file held in memory. The buffer must stay alive while
    // samples are read through read_sample(), because the result refers to file offsets only.
    DemuxResult parse(const uint8_t* data, size_t size) const;

    // Copies one encoded sample into out. Returns false if the sample lies outside data/size.
    static bool read_sample(const uint8_t* data, size_t size, const Sample& s, std::vector<uint8_t>& out);

    [[nodiscard]] const DemuxLimits& limits() const noexcept { return limits_; }

private:
    DemuxLimits limits_;
};

} // namespace aicha::mp4
