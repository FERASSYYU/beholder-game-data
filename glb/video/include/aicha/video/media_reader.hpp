#pragma once

// AICHA ENGINE media reader (FFmpeg backend).
// Opens a whole media file held in memory (MP4/MOV, MKV/WebM, AVI, MP3, WAV, OGG, FLAC, AAC, TS, FLV)
// and decodes its first video stream and first audio stream on a worker thread.
// Video frames are converted to RGBA (any source pixel format, any resolution, any frame rate).
// Audio is converted to interleaved signed 16-bit PCM. Both are delivered through bounded queues.
// The class does not touch SDL or GL, so it can be tested on the host.

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct AVFormatContext;
struct AVIOContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;
struct SwrContext;

namespace aicha::video {

struct ReaderConfig {
    size_t max_file_bytes = 256u * 1024u * 1024u;  // refuse larger inputs
    int max_video_dim = 2048;                     // longest output side (GLES 2.0 texture limit safety)
    size_t video_queue_depth = 6;                 // decoded RGBA frames kept ahead of playback
    size_t audio_queue_bytes = 1u << 20;          // decoded PCM buffered ahead of playback
    int audio_out_rate = 44100;                   // output sample rate for audio
    int audio_out_channels = 2;                   // output channel count (1 or 2)
};

struct StreamInfo {
    bool has_video = false;
    int width = 0;                 // source size
    int height = 0;
    double fps = 0.0;              // average frame rate, 0 if unknown
    std::string video_codec;       // codec name from libavcodec, e.g. "h264"
    std::string video_pix_fmt;     // source pixel format name
    bool has_audio = false;
    int audio_rate = 0;            // source sample rate
    int audio_channels = 0;        // source channel count
    std::string audio_codec;
    double duration_sec = 0.0;     // 0 if unknown
    std::string container;         // demuxer short name, e.g. "mov,mp4,m4a,3gp,3g2,mj2"
};

struct VideoFrame {
    std::vector<uint8_t> rgba;     // width*height*4, top-left origin
    int width = 0;
    int height = 0;
    double pts_sec = 0.0;          // presentation time in seconds from stream start
};

struct AudioChunk {
    std::vector<int16_t> pcm;      // interleaved, audio_out_channels channels, audio_out_rate Hz
    double pts_sec = 0.0;
};

struct ReaderStats {
    uint64_t video_frames_decoded = 0;
    uint64_t audio_chunks_decoded = 0;
    uint64_t decode_errors = 0;
    bool eof = false;
};

class MediaReader {
public:
    explicit MediaReader(ReaderConfig cfg = {});
    ~MediaReader();

    MediaReader(const MediaReader&) = delete;
    MediaReader& operator=(const MediaReader&) = delete;

    // Takes ownership of the file bytes. Returns false and fills err on failure.
    bool open(std::vector<uint8_t> data, std::string& err);

    // Starts the decode thread. Call rewind() to play again from the beginning.
    void start();
    // Stops the decode thread and waits for it.
    void stop();
    // Stops, reopens the demuxer from the kept bytes, clears queues and starts again.
    bool rewind(std::string& err);

    const StreamInfo& info() const { return info_; }
    ReaderStats stats() const;

    // Non-blocking pops. Return false when nothing is ready.
    bool pop_video(VideoFrame& out);
    // PTS of the oldest queued video frame, if any.
    bool next_video_pts(double& pts) const;
    bool pop_audio(AudioChunk& out);

    // True when decoding finished and all queues are drained (and not looping).
    bool finished() const;

private:
    bool open_internal_(std::string& err);
    void close_();
    void decode_loop_();
    void drain_video_(AVFrame* frame);
    void drain_audio_(AVFrame* frame);
    void flush_resampler_();
    void push_video_(AVFrame* frame);
    void push_audio_(AVFrame* frame);
    bool wait_space_video_();
    bool wait_space_audio_(size_t bytes);

    ReaderConfig cfg_;
    StreamInfo info_;

    std::vector<uint8_t> file_;
    std::unique_ptr<struct MemIO> mem_;
    AVIOContext* avio_ = nullptr;
    AVFormatContext* fmt_ = nullptr;
    int video_index_ = -1;
    int audio_index_ = -1;
    AVCodecContext* vctx_ = nullptr;
    AVCodecContext* actx_ = nullptr;
    SwsContext* sws_ = nullptr;
    SwrContext* swr_ = nullptr;
    int sws_src_w_ = 0, sws_src_h_ = 0, sws_src_fmt_ = -1;
    int out_w_ = 0, out_h_ = 0;
    double video_time_base_ = 0.0;
    double audio_time_base_ = 0.0;
    int64_t video_frame_count_ = 0;

    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> eof_{false};
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<VideoFrame> video_q_;
    std::deque<AudioChunk> audio_q_;
    size_t audio_bytes_ = 0;
    ReaderStats stats_{};
};

} // namespace aicha::video
