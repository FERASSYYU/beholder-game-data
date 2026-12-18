// AICHA ENGINE 0.1 - GLB viewer (second experiment).
// Loads GLB models from the APK assets with aicha::glb, renders them with GLES 2.0,
// and shows diagnostics. Tap the screen to cycle to the next model.

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_opengl3.h"

#include "aicha/glb/glb_loader.hpp"
#include "glb_viewer.hpp"

namespace {

constexpr const char* kModels[] = {"A01_spruce_small.glb", "A07_oak.glb", "C09_pier.glb"};
constexpr int kModelCount = static_cast<int>(sizeof(kModels) / sizeof(kModels[0]));

SDL_Window* g_window = nullptr;
SDL_GLContext g_gl = nullptr;
aicha::viewer::GlbViewer g_viewer;
aicha::glb::GlbAssetLoader g_loader;
int g_current = -1;
int g_last_w = 0, g_last_h = 0;
int g_drawable_w = 0, g_drawable_h = 0;
std::string g_load_error;
std::string g_api = "OpenGL ES 2.0";
std::string g_renderer;
Uint64 g_last_counter = 0;
double g_freq = 1.0;
float g_time = 0.0f;
float g_fps_inst = 0.0f, g_fps_avg = 0.0f, g_frame_ms = 0.0f;
float g_dt_hist[60] = {};
int g_dt_count = 0, g_dt_index = 0;

// Resident memory of this process (Linux/Android /proc). Returns kB or -1.
long read_rss_kb() {
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[256];
    long kb = -1;
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strncmp(line, "VmRSS:", 6) == 0) {
            kb = std::strtol(line + 6, nullptr, 10);
            break;
        }
    }
    std::fclose(f);
    return kb;
}

// Reads a file from the APK assets through SDL (SDL3 maps relative paths to Android assets).
bool read_asset(const char* name, std::vector<uint8_t>& out) {
    std::string path = std::string("models/") + name;
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) {
        g_load_error = std::string("cannot open asset ") + path + ": " + SDL_GetError();
        return false;
    }
    const Sint64 size = SDL_GetIOSize(io);
    if (size <= 0) {
        SDL_CloseIO(io);
        g_load_error = "asset has no size";
        return false;
    }
    out.resize(static_cast<size_t>(size));
    const size_t got = SDL_ReadIO(io, out.data(), out.size());
    SDL_CloseIO(io);
    if (got != out.size()) {
        g_load_error = "short read on " + path;
        return false;
    }
    return true;
}

bool load_model(int index) {
    g_load_error.clear();
    std::vector<uint8_t> bytes;
    if (!read_asset(kModels[index], bytes)) {
        std::printf("GLB viewer: %s\n", g_load_error.c_str());
        return false;
    }

    const Uint64 t0 = SDL_GetPerformanceCounter();
    aicha::glb::ModelLoadResult res = g_loader.load_from_memory(bytes.data(), bytes.size(), kModels[index]);
    const Uint64 t1 = SDL_GetPerformanceCounter();
    if (!res.ok()) {
        g_load_error = res.error.format();
        std::printf("GLB viewer: load failed: %s\n", g_load_error.c_str());
        return false;
    }

    aicha::viewer::ModelStats stats;
    stats.load_ms = static_cast<double>(t1 - t0) * 1000.0 / g_freq;
    const Uint64 t2 = SDL_GetPerformanceCounter();
    const bool ok = g_viewer.set_model(res.asset, stats);
    const Uint64 t3 = SDL_GetPerformanceCounter();
    aicha::viewer::ModelStats& s = const_cast<aicha::viewer::ModelStats&>(g_viewer.stats());
    s.upload_ms = static_cast<double>(t3 - t2) * 1000.0 / g_freq;

    std::printf("GLB viewer: %s OK meshes=%zu prims=%zu verts=%zu tris=%zu mats=%zu textures=%zu "
                "nodes=%zu draws=%zu skipped=%zu gpu_bytes=%zu load_ms=%.2f upload_ms=%.2f rss_kb=%ld\n",
                kModels[index], s.meshes, s.primitives, s.vertices, s.triangles, s.materials, s.textures,
                s.nodes, s.draw_calls, s.skipped_primitives, s.gpu_bytes, s.load_ms, s.upload_ms, read_rss_kb());
    for (const std::string& w : s.warnings) std::printf("GLB viewer: warning: %s\n", w.c_str());
    g_current = index;
    return ok;
}

void update_fps(float real_dt) {
    g_dt_hist[g_dt_index] = real_dt;
    g_dt_index = (g_dt_index + 1) % 60;
    g_dt_count = std::min(g_dt_count + 1, 60);
    float sum = 0.0f;
    for (int i = 0; i < g_dt_count; ++i) sum += g_dt_hist[i];
    g_fps_avg = sum > 0.0f ? static_cast<float>(g_dt_count) / sum : 0.0f;
    g_fps_inst = real_dt > 0.0f ? 1.0f / real_dt : 0.0f;
    g_frame_ms = real_dt * 1000.0f;
}

void draw_overlay() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.45f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("perf", nullptr, flags)) {
        ImGui::Text("FPS: %.1f  avg(60): %.1f  frame: %.2f ms", g_fps_inst, g_fps_avg, g_frame_ms);
        ImGui::Text("API: %s  renderer: %s", g_api.c_str(), g_renderer.c_str());
        ImGui::Text("Screen: %dx%d  drawable: %dx%d", g_last_w, g_last_h, g_drawable_w, g_drawable_h);
        const long rss = read_rss_kb();
        if (rss >= 0) ImGui::Text("RSS: %.1f MB", rss / 1024.0f);
        if (g_current >= 0) {
            const aicha::viewer::ModelStats& s = g_viewer.stats();
            ImGui::Separator();
            ImGui::Text("Model %d/%d: %s", g_current + 1, kModelCount, kModels[g_current]);
            ImGui::Text("Meshes: %zu  Primitives: %zu  Draws: %zu", s.meshes, s.primitives, s.draw_calls);
            ImGui::Text("Vertices: %zu  Triangles: %zu", s.vertices, s.triangles);
            ImGui::Text("Materials: %zu  Textures: %zu  Nodes: %zu", s.materials, s.textures, s.nodes);
            ImGui::Text("GPU bytes: %zu  Skipped prims: %zu", s.gpu_bytes, s.skipped_primitives);
            ImGui::Text("Load: %.2f ms  Upload: %.2f ms", s.load_ms, s.upload_ms);
        }
        if (!g_load_error.empty()) ImGui::TextWrapped("Error: %s", g_load_error.c_str());
        ImGui::TextDisabled("Tap to change model");
    }
    ImGui::End();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

SDL_AppResult SDL_AppInit(void** appstate, int, char**) {
    *appstate = nullptr;
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::printf("SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    g_window = SDL_CreateWindow("AICHA ENGINE 0.1 - GLB", 1280, 720,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!g_window) return SDL_APP_FAILURE;
    g_gl = SDL_GL_CreateContext(g_window);
    if (!g_gl) return SDL_APP_FAILURE;
    SDL_GL_SetSwapInterval(1);

    const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char* ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    g_api = ver ? ver : "unknown";
    g_renderer = ren ? ren : "unknown";
    std::printf("GLB viewer: GL version=%s renderer=%s\n", g_api.c_str(), g_renderer.c_str());

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplSDL3_InitForOpenGL(g_window, g_gl);
    ImGui_ImplOpenGL3_Init("#version 100");

    if (!g_viewer.init()) return SDL_APP_FAILURE;
    g_freq = static_cast<double>(SDL_GetPerformanceFrequency());
    g_last_counter = SDL_GetPerformanceCounter();
    load_model(0);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void*, SDL_Event* event) {
    ImGui_ImplSDL3_ProcessEvent(event);
    if (event->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_FINGER_DOWN ||
        (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.which != SDL_TOUCH_MOUSEID)) {
        load_model((g_current + 1) % kModelCount);
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void*) {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float real_dt = static_cast<float>(static_cast<double>(now - g_last_counter) / g_freq);
    g_last_counter = now;
    update_fps(real_dt);
    g_time += std::min(real_dt, 0.1f);

    SDL_GetWindowSize(g_window, &g_last_w, &g_last_h);
    SDL_GetWindowSizeInPixels(g_window, &g_drawable_w, &g_drawable_h);

    glClearColor(0.10f, 0.12f, 0.16f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    g_viewer.draw(g_drawable_w, g_drawable_h, g_time);
    draw_overlay();
    SDL_GL_SwapWindow(g_window);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void*, SDL_AppResult) {
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    g_viewer.release_model();
    if (g_gl) SDL_GL_DestroyContext(g_gl);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
}
