// AICHA ENGINE 0.3 - media player (test build, video and audio decoding through FFmpeg).
// Plays the media files bundled under assets/media (MP4/MOV, WebM, MKV, AVI, MP3, WAV, ...).
// Video is decoded on a worker thread (MediaReader), uploaded as RGBA textures (GLES 2.0)
// and shown aspect-fit. Audio is pushed to the default SDL playback device.
// Tap the screen to move to the next file. Files loop when they reach the end.
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_opengl3.h"
#include "aicha/video/media_reader.hpp"

namespace {

constexpr const char* kMedia[] = {"sample.mp4", "tone.mp3", "clip.webm"};
constexpr int kMediaCount = static_cast<int>(sizeof(kMedia) / sizeof(kMedia[0]));
constexpr int kAudioRate = 44100;
constexpr int kAudioChannels = 2;
constexpr int kAudioAheadBytes = kAudioRate * kAudioChannels * 2 / 4;  // keep about 250 ms queued

SDL_Window* g_window = nullptr;
SDL_GLContext g_gl = nullptr;
SDL_AudioStream* g_audio = nullptr;
GLuint g_program = 0, g_tex = 0, g_vbo = 0;
GLint g_loc_pos = -1, g_loc_uv = -1, g_loc_scale = -1, g_loc_sampler = -1;
double g_freq = 1.0;
Uint64 g_last_counter = 0;
double g_fps_accum = 0.0;
int g_fps_frames = 0;
float g_fps = 0.0f;

int g_index = 0;
std::unique_ptr<aicha::video::MediaReader> g_reader;
std::string g_load_error;
aicha::video::VideoFrame g_frame;       // frame currently shown
bool g_has_frame = false;
int g_tex_w = 0, g_tex_h = 0;
double g_clock = 0.0;                   // seconds since playback of the current file started
int g_loops = 0;
std::string g_api = "unknown";

// Reads a whole asset from the APK (or disk on desktop) through SDL.
bool read_asset(const std::string& path, std::vector<uint8_t>& out, std::string& err) {
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) { err = std::string("cannot open ") + path + ": " + SDL_GetError(); return false; }
    const Sint64 size = SDL_GetIOSize(io);
    if (size <= 0) { SDL_CloseIO(io); err = path + " is empty"; return false; }
    out.resize(static_cast<size_t>(size));
    const size_t got = SDL_ReadIO(io, out.data(), out.size());
    SDL_CloseIO(io);
    if (got != out.size()) { err = path + " short read"; return false; }
    return true;
}

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {0};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::printf("shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool init_gl() {
    const char* vs =
        "attribute vec2 a_pos;\n"
        "attribute vec2 a_uv;\n"
        "uniform vec2 u_scale;\n"
        "varying vec2 v_uv;\n"
        "void main() {\n"
        "  gl_Position = vec4(a_pos * u_scale, 0.0, 1.0);\n"
        "  v_uv = a_uv;\n"
        "}\n";
    const char* fs =
        "precision mediump float;\n"
        "uniform sampler2D u_tex;\n"
        "varying vec2 v_uv;\n"
        "void main() { gl_FragColor = texture2D(u_tex, v_uv); }\n";
    GLuint v = compile(GL_VERTEX_SHADER, vs);
    GLuint f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return false;
    g_program = glCreateProgram();
    glAttachShader(g_program, v);
    glAttachShader(g_program, f);
    glLinkProgram(g_program);
    GLint ok = 0;
    glGetProgramiv(g_program, GL_LINK_STATUS, &ok);
    if (!ok) { std::printf("program link failed\n"); return false; }
    g_loc_pos = glGetAttribLocation(g_program, "a_pos");
    g_loc_uv = glGetAttribLocation(g_program, "a_uv");
    g_loc_scale = glGetUniformLocation(g_program, "u_scale");
    g_loc_sampler = glGetUniformLocation(g_program, "u_tex");

    // Full-screen quad: x, y, u, v (triangle strip).
    const float quad[] = {
        -1.f, -1.f, 0.f, 1.f,
         1.f, -1.f, 1.f, 1.f,
        -1.f,  1.f, 0.f, 0.f,
         1.f,  1.f, 1.f, 0.f,
    };
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);

    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    return true;
}

void stop_current() {
    if (g_reader) { g_reader->stop(); g_reader.reset(); }
    g_has_frame = false;
    g_clock = 0.0;
    if (g_audio) SDL_ClearAudioStream(g_audio);
}

bool load_media(int index) {
    stop_current();
    g_index = ((index % kMediaCount) + kMediaCount) % kMediaCount;
    g_loops = 0;
    std::vector<uint8_t> bytes;
    std::string err;
    const std::string path = std::string("media/") + kMedia[g_index];
    if (!read_asset(path, bytes, err)) { g_load_error = err; return false; }

    g_reader = std::make_unique<aicha::video::MediaReader>();
    if (!g_reader->open(std::move(bytes), err)) { g_load_error = err; g_reader.reset(); return false; }
    g_load_error.clear();
    g_reader->start();
    std::printf("media: %s container=%s codec=%s %dx%d fps=%.2f audio=%s\n", kMedia[g_index],
                g_reader->info().container.c_str(), g_reader->info().video_codec.c_str(),
                g_reader->info().width, g_reader->info().height, g_reader->info().fps,
                g_reader->info().audio_codec.c_str());
    return true;
}

void upload_frame(const aicha::video::VideoFrame& f) {
    glBindTexture(GL_TEXTURE_2D, g_tex);
    if (f.width != g_tex_w || f.height != g_tex_h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, f.width, f.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.rgba.data());
        g_tex_w = f.width;
        g_tex_h = f.height;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, f.width, f.height, GL_RGBA, GL_UNSIGNED_BYTE, f.rgba.data());
    }
}

void pump_media(float dt) {
    if (!g_reader) return;
    g_clock += dt;

    // Audio: keep the device queue short; the reader holds the rest.
    if (g_audio) {
        aicha::video::AudioChunk ac;
        while (SDL_GetAudioStreamQueued(g_audio) < kAudioAheadBytes && g_reader->pop_audio(ac)) {
            SDL_PutAudioStreamData(g_audio, ac.pcm.data(), static_cast<int>(ac.pcm.size() * sizeof(int16_t)));
        }
    }

    // Video: show the newest frame whose timestamp has been reached.
    double pts = 0.0;
    while (g_reader->next_video_pts(pts) && pts <= g_clock) {
        aicha::video::VideoFrame f;
        if (!g_reader->pop_video(f)) break;
        g_frame = std::move(f);
        g_has_frame = true;
    }
    if (g_has_frame) upload_frame(g_frame);

    // End of file: restart the same file from the beginning.
    if (g_reader->finished() && !g_reader->next_video_pts(pts)) {
        std::string err;
        if (g_reader->rewind(err)) {
            g_clock = 0.0;
            ++g_loops;
            if (g_audio) SDL_ClearAudioStream(g_audio);
        } else {
            g_load_error = "loop failed: " + err;
            stop_current();
        }
    }
}

void draw_video() {
    glClearColor(0.02f, 0.02f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!g_has_frame || g_tex_w <= 0 || g_tex_h <= 0) return;

    int dw = 0, dh = 0;
    SDL_GetWindowSizeInPixels(g_window, &dw, &dh);
    if (dw <= 0 || dh <= 0) return;
    // Aspect-fit the frame inside the drawable.
    const float win_ar = static_cast<float>(dw) / dh;
    const float vid_ar = static_cast<float>(g_tex_w) / g_tex_h;
    float sx = 1.0f, sy = 1.0f;
    if (vid_ar > win_ar) sy = win_ar / vid_ar; else sx = vid_ar / win_ar;

    glViewport(0, 0, dw, dh);
    glUseProgram(g_program);
    glUniform2f(g_loc_scale, sx, sy);
    glUniform1i(g_loc_sampler, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray(g_loc_pos);
    glVertexAttribPointer(g_loc_pos, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(g_loc_uv);
    glVertexAttribPointer(g_loc_uv, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(g_loc_pos);
    glDisableVertexAttribArray(g_loc_uv);
}

void draw_overlay() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("AICHA ENGINE 0.3 - media", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    ImGui::Text("FPS %.1f   file %d/%d: %s", g_fps, g_index + 1, kMediaCount, kMedia[g_index]);
    ImGui::Text("API %s", g_api.c_str());
    if (g_reader) {
        const auto& i = g_reader->info();
        const auto st = g_reader->stats();
        ImGui::Separator();
        ImGui::Text("container %s", i.container.c_str());
        ImGui::Text("video %s %dx%d %s fps %.2f", i.has_video ? i.video_codec.c_str() : "none",
                    i.width, i.height, i.video_pix_fmt.c_str(), i.fps);
        ImGui::Text("audio %s %d Hz %d ch -> PCM16 %d Hz stereo",
                    i.has_audio ? i.audio_codec.c_str() : "none", i.audio_rate, i.audio_channels, kAudioRate);
        ImGui::Text("duration %.2f s   clock %.2f s   loops %d", i.duration_sec, g_clock, g_loops);
        ImGui::Text("decoded video %llu  audio %llu  errors %llu  eof %s",
                    static_cast<unsigned long long>(st.video_frames_decoded),
                    static_cast<unsigned long long>(st.audio_chunks_decoded),
                    static_cast<unsigned long long>(st.decode_errors), st.eof ? "yes" : "no");
    }
    if (!g_load_error.empty()) ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f), "%s", g_load_error.c_str());
    ImGui::TextDisabled("tap: next file");
    ImGui::End();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

SDL_AppResult SDL_AppInit(void**, int, char**) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_AUDIO)) {
        std::printf("SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    g_window = SDL_CreateWindow("AICHA ENGINE 0.3 - media", 1280, 720,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!g_window) return SDL_APP_FAILURE;
    g_gl = SDL_GL_CreateContext(g_window);
    if (!g_gl) return SDL_APP_FAILURE;
    SDL_GL_SetSwapInterval(1);
    const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    g_api = ver ? ver : "unknown";

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForOpenGL(g_window, g_gl);
    ImGui_ImplOpenGL3_Init("#version 100");

    if (!init_gl()) return SDL_APP_FAILURE;

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = kAudioChannels;
    spec.freq = kAudioRate;
    g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (g_audio) SDL_ResumeAudioStreamDevice(g_audio);
    else std::printf("audio unavailable: %s\n", SDL_GetError());

    g_freq = static_cast<double>(SDL_GetPerformanceFrequency());
    g_last_counter = SDL_GetPerformanceCounter();
    load_media(0);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void*, SDL_Event* event) {
    ImGui_ImplSDL3_ProcessEvent(event);
    if (event->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_FINGER_DOWN ||
        (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.which != SDL_TOUCH_MOUSEID)) {
        load_media(g_index + 1);
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void*) {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float dt = static_cast<float>(static_cast<double>(now - g_last_counter) / g_freq);
    g_last_counter = now;
    g_fps_accum += dt;
    ++g_fps_frames;
    if (g_fps_accum >= 0.5) {
        g_fps = static_cast<float>(g_fps_frames / g_fps_accum);
        g_fps_accum = 0.0;
        g_fps_frames = 0;
    }

    pump_media(std::min(dt, 0.1f));
    draw_video();
    draw_overlay();
    SDL_GL_SwapWindow(g_window);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void*, SDL_AppResult) {
    stop_current();
    if (g_audio) SDL_DestroyAudioStream(g_audio);
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (g_gl) SDL_GL_DestroyContext(g_gl);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
}
