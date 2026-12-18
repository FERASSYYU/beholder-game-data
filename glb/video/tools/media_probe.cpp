// Host test tool: decodes a media file through MediaReader and prints a short summary.
// Usage: media_probe <file>
#include "aicha/video/media_reader.hpp"

#include <chrono>
#include <thread>
#include <cstdio>
#include <fstream>
#include <iterator>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: media_probe <file>\n"); return 2; }
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) { std::fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    aicha::video::MediaReader reader;
    std::string err;
    if (!reader.open(std::move(bytes), err)) { std::printf("open failed: %s\n", err.c_str()); return 1; }

    const auto& i = reader.info();
    std::printf("container=%s video=%d %dx%d codec=%s pix=%s fps=%.3f\n", i.container.c_str(), i.has_video,
                i.width, i.height, i.video_codec.c_str(), i.video_pix_fmt.c_str(), i.fps);
    std::printf("audio=%d codec=%s rate=%d ch=%d duration=%.3fs\n", i.has_audio, i.audio_codec.c_str(),
                i.audio_rate, i.audio_channels, i.duration_sec);

    reader.start();
    const auto t0 = std::chrono::steady_clock::now();
    size_t video_frames = 0, audio_samples = 0;
    int out_w = 0, out_h = 0;
    double last_pts = -1.0;
    bool monotonic = true;
    while (!reader.finished()) {
        aicha::video::VideoFrame vf;
        while (reader.pop_video(vf)) {
            ++video_frames;
            out_w = vf.width;
            out_h = vf.height;
            if (vf.pts_sec < last_pts) monotonic = false;
            last_pts = vf.pts_sec;
        }
        aicha::video::AudioChunk ac;
        while (reader.pop_audio(ac)) audio_samples += ac.pcm.size();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const auto st = reader.stats();
    std::printf("decoded video_frames=%zu out=%dx%d audio_samples=%zu pts_monotonic=%d errors=%llu time=%.3fs\n",
                video_frames, out_w, out_h, audio_samples, monotonic ? 1 : 0,
                static_cast<unsigned long long>(st.decode_errors), secs);
    reader.stop();
    return st.decode_errors == 0 ? 0 : 1;
}
