#include "aicha/video/media_reader.hpp"

#include <algorithm>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace aicha::video {

namespace {

constexpr int kIoBufferBytes = 64 * 1024;

std::string av_err_text(int code) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(code, buf, sizeof(buf));
    return std::string(buf);
}

} // namespace

// In-memory byte source for libavformat custom IO. Holds no ownership.
struct MemIO {
    const uint8_t* data;
    int64_t size;
    int64_t pos;
};

static int mem_read(void* opaque, uint8_t* buf, int buf_size) {
    auto* m = static_cast<MemIO*>(opaque);
    if (m->pos >= m->size) return AVERROR_EOF;
    const int64_t n = std::min<int64_t>(buf_size, m->size - m->pos);
    std::memcpy(buf, m->data + m->pos, static_cast<size_t>(n));
    m->pos += n;
    return static_cast<int>(n);
}

static int64_t mem_seek(void* opaque, int64_t off, int whence) {
    auto* m = static_cast<MemIO*>(opaque);
    if (whence == AVSEEK_SIZE) return m->size;
    int64_t base = 0;
    switch (whence & ~AVSEEK_FORCE) {
        case SEEK_SET: base = 0; break;
        case SEEK_CUR: base = m->pos; break;
        case SEEK_END: base = m->size; break;
        default: return -1;
    }
    const int64_t np = base + off;
    if (np < 0 || np > m->size) return -1;
    m->pos = np;
    return np;
}

MediaReader::MediaReader(ReaderConfig cfg) : cfg_(cfg) {}

MediaReader::~MediaReader() { close_(); }

bool MediaReader::open(std::vector<uint8_t> data, std::string& err) {
    close_();
    if (data.empty()) { err = "empty input"; return false; }
    if (data.size() > cfg_.max_file_bytes) { err = "file exceeds max_file_bytes"; return false; }
    file_ = std::move(data);
    return open_internal_(err);
}

bool MediaReader::open_internal_(std::string& err) {
    mem_ = std::make_unique<MemIO>(MemIO{file_.data(), static_cast<int64_t>(file_.size()), 0});

    auto* io_buf = static_cast<unsigned char*>(av_malloc(kIoBufferBytes));
    if (!io_buf) { err = "out of memory (io buffer)"; return false; }
    avio_ = avio_alloc_context(io_buf, kIoBufferBytes, 0, mem_.get(), mem_read, nullptr, mem_seek);
    if (!avio_) { av_free(io_buf); err = "avio_alloc_context failed"; return false; }

    fmt_ = avformat_alloc_context();
    if (!fmt_) { err = "avformat_alloc_context failed"; return false; }
    fmt_->pb = avio_;
    fmt_->flags |= AVFMT_FLAG_CUSTOM_IO;

    int r = avformat_open_input(&fmt_, nullptr, nullptr, nullptr);
    if (r < 0) { fmt_ = nullptr; err = "unsupported or corrupt container: " + av_err_text(r); return false; }
    r = avformat_find_stream_info(fmt_, nullptr);
    if (r < 0) { err = "cannot read stream info: " + av_err_text(r); return false; }

    info_ = StreamInfo{};
    info_.container = fmt_->iformat && fmt_->iformat->name ? fmt_->iformat->name : "unknown";
    if (fmt_->duration != AV_NOPTS_VALUE && fmt_->duration > 0)
        info_.duration_sec = static_cast<double>(fmt_->duration) / AV_TIME_BASE;

    for (unsigned i = 0; i < fmt_->nb_streams; ++i) {
        AVStream* st = fmt_->streams[i];
        const AVCodecParameters* par = st->codecpar;
        if (par->codec_type == AVMEDIA_TYPE_VIDEO) {
            if (st->disposition & AV_DISPOSITION_ATTACHED_PIC) continue;  // cover art, not video
            if (video_index_ >= 0) continue;                              // first video stream only
            video_index_ = static_cast<int>(i);
            info_.video_codec = avcodec_get_name(par->codec_id);
            info_.width = par->width;
            info_.height = par->height;
            const AVRational fr = st->avg_frame_rate.num && st->avg_frame_rate.den ? st->avg_frame_rate : st->r_frame_rate;
            info_.fps = fr.num && fr.den ? av_q2d(fr) : 0.0;
            video_time_base_ = av_q2d(st->time_base);
            const AVCodec* dec = avcodec_find_decoder(par->codec_id);
            if (dec) {
                vctx_ = avcodec_alloc_context3(dec);
                if (vctx_ && avcodec_parameters_to_context(vctx_, par) >= 0 && avcodec_open2(vctx_, dec, nullptr) >= 0) {
                    info_.has_video = true;
                } else {
                    avcodec_free_context(&vctx_);
                }
            }
        } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
            if (audio_index_ >= 0) continue;                              // first audio stream only
            audio_index_ = static_cast<int>(i);
            info_.audio_codec = avcodec_get_name(par->codec_id);
            info_.audio_rate = par->sample_rate;
            info_.audio_channels = par->ch_layout.nb_channels;
            audio_time_base_ = av_q2d(st->time_base);
            const AVCodec* dec = avcodec_find_decoder(par->codec_id);
            if (dec) {
                actx_ = avcodec_alloc_context3(dec);
                if (actx_ && avcodec_parameters_to_context(actx_, par) >= 0 && avcodec_open2(actx_, dec, nullptr) >= 0) {
                    info_.has_audio = true;
                } else {
                    avcodec_free_context(&actx_);
                }
            }
        }
    }

    if (!info_.has_video && !info_.has_audio) {
        err = "no decodable video or audio stream (video codec: " + info_.video_codec +
              ", audio codec: " + info_.audio_codec + ")";
        return false;
    }
    if (info_.has_video) {
        info_.video_pix_fmt = vctx_->pix_fmt >= 0 && av_get_pix_fmt_name(vctx_->pix_fmt)
                                  ? av_get_pix_fmt_name(vctx_->pix_fmt) : "unknown";
    }
    err.clear();
    return true;
}

void MediaReader::close_() {
    stop();
    if (swr_) swr_free(&swr_);
    if (sws_) { sws_freeContext(sws_); sws_ = nullptr; }
    if (vctx_) avcodec_free_context(&vctx_);
    if (actx_) avcodec_free_context(&actx_);
    if (fmt_) avformat_close_input(&fmt_);
    if (avio_) {
        av_freep(&avio_->buffer);
        avio_context_free(&avio_);
    }
    mem_.reset();
    video_index_ = audio_index_ = -1;
    sws_src_w_ = sws_src_h_ = 0;
    sws_src_fmt_ = -1;
    out_w_ = out_h_ = 0;
    video_frame_count_ = 0;
    {
        std::lock_guard<std::mutex> lock(mu_);
        video_q_.clear();
        audio_q_.clear();
        audio_bytes_ = 0;
        stats_ = ReaderStats{};
    }
    eof_ = false;
}

void MediaReader::start() {
    if (running_.load() || !fmt_) return;
    running_ = true;
    eof_ = false;
    worker_ = std::thread(&MediaReader::decode_loop_, this);
}

void MediaReader::stop() {
    if (!worker_.joinable()) { running_ = false; return; }
    running_ = false;
    cv_.notify_all();
    worker_.join();
}

bool MediaReader::rewind(std::string& err) {
    stop();
    if (swr_) swr_free(&swr_);
    if (sws_) { sws_freeContext(sws_); sws_ = nullptr; }
    if (vctx_) avcodec_free_context(&vctx_);
    if (actx_) avcodec_free_context(&actx_);
    if (fmt_) avformat_close_input(&fmt_);
    if (avio_) { av_freep(&avio_->buffer); avio_context_free(&avio_); }
    video_index_ = audio_index_ = -1;
    sws_src_w_ = sws_src_h_ = 0;
    sws_src_fmt_ = -1;
    out_w_ = out_h_ = 0;
    video_frame_count_ = 0;
    {
        std::lock_guard<std::mutex> lock(mu_);
        video_q_.clear();
        audio_q_.clear();
        audio_bytes_ = 0;
        stats_ = ReaderStats{};
    }
    eof_ = false;
    if (!open_internal_(err)) return false;
    start();
    return true;
}

ReaderStats MediaReader::stats() const {
    std::lock_guard<std::mutex> lock(mu_);
    return stats_;
}

bool MediaReader::pop_video(VideoFrame& out) {
    std::lock_guard<std::mutex> lock(mu_);
    if (video_q_.empty()) return false;
    out = std::move(video_q_.front());
    video_q_.pop_front();
    cv_.notify_all();
    return true;
}

bool MediaReader::next_video_pts(double& pts) const {
    std::lock_guard<std::mutex> lock(mu_);
    if (video_q_.empty()) return false;
    pts = video_q_.front().pts_sec;
    return true;
}

bool MediaReader::pop_audio(AudioChunk& out) {
    std::lock_guard<std::mutex> lock(mu_);
    if (audio_q_.empty()) return false;
    out = std::move(audio_q_.front());
    audio_q_.pop_front();
    audio_bytes_ -= out.pcm.size() * sizeof(int16_t);
    cv_.notify_all();
    return true;
}

bool MediaReader::finished() const {
    std::lock_guard<std::mutex> lock(mu_);
    return eof_.load() && video_q_.empty() && audio_q_.empty();
}

bool MediaReader::wait_space_video_() {
    std::unique_lock<std::mutex> lock(mu_);
    cv_.wait(lock, [&] { return !running_.load() || video_q_.size() < cfg_.video_queue_depth; });
    return running_.load();
}

bool MediaReader::wait_space_audio_(size_t bytes) {
    std::unique_lock<std::mutex> lock(mu_);
    cv_.wait(lock, [&] {
        return !running_.load() || audio_bytes_ == 0 || audio_bytes_ + bytes <= cfg_.audio_queue_bytes;
    });
    return running_.load();
}

void MediaReader::push_video_(AVFrame* frame) {
    if (!wait_space_video_()) return;

    if (!sws_ || sws_src_w_ != frame->width || sws_src_h_ != frame->height || sws_src_fmt_ != frame->format) {
        if (sws_) sws_freeContext(sws_);
        int ow = frame->width, oh = frame->height;
        const int longest = std::max(ow, oh);
        if (cfg_.max_video_dim > 0 && longest > cfg_.max_video_dim) {
            const double k = static_cast<double>(cfg_.max_video_dim) / longest;
            ow = std::max(1, static_cast<int>(ow * k));
            oh = std::max(1, static_cast<int>(oh * k));
        }
        out_w_ = ow;
        out_h_ = oh;
        sws_ = sws_getContext(frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
                              out_w_, out_h_, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        sws_src_w_ = frame->width;
        sws_src_h_ = frame->height;
        sws_src_fmt_ = frame->format;
        if (!sws_) {
            std::lock_guard<std::mutex> lock(mu_);
            ++stats_.decode_errors;
            return;
        }
    }

    VideoFrame vf;
    vf.width = out_w_;
    vf.height = out_h_;
    vf.rgba.resize(static_cast<size_t>(out_w_) * out_h_ * 4);
    uint8_t* dst[4] = {vf.rgba.data(), nullptr, nullptr, nullptr};
    const int dst_stride[4] = {out_w_ * 4, 0, 0, 0};
    sws_scale(sws_, frame->data, frame->linesize, 0, frame->height, dst, dst_stride);

    if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
        vf.pts_sec = static_cast<double>(frame->best_effort_timestamp) * video_time_base_;
    else if (info_.fps > 0.0)
        vf.pts_sec = static_cast<double>(video_frame_count_) / info_.fps;
    ++video_frame_count_;

    std::lock_guard<std::mutex> lock(mu_);
    video_q_.push_back(std::move(vf));
    ++stats_.video_frames_decoded;
    cv_.notify_all();
}

void MediaReader::push_audio_(AVFrame* frame) {
    if (!swr_) {
        AVChannelLayout fallback{};
        const AVChannelLayout* in = &frame->ch_layout;
        if (frame->ch_layout.nb_channels <= 0) {
            av_channel_layout_default(&fallback, 2);
            in = &fallback;
        }
        AVChannelLayout out{};
        av_channel_layout_default(&out, cfg_.audio_out_channels);
        const int r = swr_alloc_set_opts2(&swr_, &out, AV_SAMPLE_FMT_S16, cfg_.audio_out_rate,
                                          in, static_cast<AVSampleFormat>(frame->format),
                                          frame->sample_rate, 0, nullptr);
        av_channel_layout_uninit(&out);
        av_channel_layout_uninit(&fallback);
        if (r < 0 || !swr_ || swr_init(swr_) < 0) {
            if (swr_) swr_free(&swr_);
            std::lock_guard<std::mutex> lock(mu_);
            ++stats_.decode_errors;
            return;
        }
    }

    const int ch = cfg_.audio_out_channels;
    const int64_t max_out = av_rescale_rnd(swr_get_delay(swr_, frame->sample_rate) + frame->nb_samples,
                                           cfg_.audio_out_rate, frame->sample_rate, AV_ROUND_UP);
    AudioChunk ac;
    ac.pcm.resize(static_cast<size_t>(max_out) * ch);
    uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(ac.pcm.data())};
    const uint8_t* in_planes[AV_NUM_DATA_POINTERS] = {};
    const int planes = av_sample_fmt_is_planar(static_cast<AVSampleFormat>(frame->format)) ? frame->ch_layout.nb_channels : 1;
    for (int p = 0; p < planes && p < AV_NUM_DATA_POINTERS; ++p) in_planes[p] = frame->extended_data[p];
    const int n = swr_convert(swr_, out_planes, static_cast<int>(max_out), in_planes, frame->nb_samples);
    if (n < 0) {
        std::lock_guard<std::mutex> lock(mu_);
        ++stats_.decode_errors;
        return;
    }
    ac.pcm.resize(static_cast<size_t>(n) * ch);
    if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
        ac.pts_sec = static_cast<double>(frame->best_effort_timestamp) * audio_time_base_;

    const size_t bytes = ac.pcm.size() * sizeof(int16_t);
    if (!wait_space_audio_(bytes)) return;

    std::lock_guard<std::mutex> lock(mu_);
    audio_bytes_ += bytes;
    audio_q_.push_back(std::move(ac));
    ++stats_.audio_chunks_decoded;
    cv_.notify_all();
}

void MediaReader::flush_resampler_() {
    // Pull out samples still buffered inside the resampler (converter delay).
    const int64_t delay = swr_get_delay(swr_, cfg_.audio_out_rate);
    if (delay <= 0) return;
    AudioChunk ac;
    ac.pcm.resize(static_cast<size_t>(delay) * cfg_.audio_out_channels);
    uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(ac.pcm.data())};
    const int n = swr_convert(swr_, out_planes, static_cast<int>(delay), nullptr, 0);
    if (n <= 0) return;
    ac.pcm.resize(static_cast<size_t>(n) * cfg_.audio_out_channels);
    const size_t bytes = ac.pcm.size() * sizeof(int16_t);
    if (!wait_space_audio_(bytes)) return;
    std::lock_guard<std::mutex> lock(mu_);
    audio_bytes_ += bytes;
    audio_q_.push_back(std::move(ac));
    ++stats_.audio_chunks_decoded;
    cv_.notify_all();
}

void MediaReader::drain_video_(AVFrame* frame) {
    while (running_.load()) {
        const int r = avcodec_receive_frame(vctx_, frame);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return;
        if (r < 0) { std::lock_guard<std::mutex> lock(mu_); ++stats_.decode_errors; return; }
        push_video_(frame);
        av_frame_unref(frame);
    }
}

void MediaReader::drain_audio_(AVFrame* frame) {
    while (running_.load()) {
        const int r = avcodec_receive_frame(actx_, frame);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return;
        if (r < 0) { std::lock_guard<std::mutex> lock(mu_); ++stats_.decode_errors; return; }
        push_audio_(frame);
        av_frame_unref(frame);
    }
}

void MediaReader::decode_loop_() {
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    if (!pkt || !frame) { running_ = false; av_packet_free(&pkt); av_frame_free(&frame); return; }

    while (running_.load()) {
        const int r = av_read_frame(fmt_, pkt);
        if (r == AVERROR_EOF) break;
        if (r < 0) {
            std::lock_guard<std::mutex> lock(mu_);
            ++stats_.decode_errors;
            break;
        }
        if (pkt->stream_index == video_index_ && vctx_) {
            if (avcodec_send_packet(vctx_, pkt) < 0) { std::lock_guard<std::mutex> lock(mu_); ++stats_.decode_errors; }
            drain_video_(frame);
        } else if (pkt->stream_index == audio_index_ && actx_) {
            if (avcodec_send_packet(actx_, pkt) < 0) { std::lock_guard<std::mutex> lock(mu_); ++stats_.decode_errors; }
            drain_audio_(frame);
        }
        av_packet_unref(pkt);
    }

    // End of stream: flush both decoders so the last frames are not lost.
    if (running_.load() && vctx_) { avcodec_send_packet(vctx_, nullptr); drain_video_(frame); }
    if (running_.load() && actx_) { avcodec_send_packet(actx_, nullptr); drain_audio_(frame); }
    if (running_.load() && swr_) flush_resampler_();

    {
        std::lock_guard<std::mutex> lock(mu_);
        stats_.eof = true;
    }
    eof_ = true;
    av_packet_free(&pkt);
    av_frame_free(&frame);
}

} // namespace aicha::video
