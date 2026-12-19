// AICHA ENGINE 0.4 - prototype world. Loads all bundled GLB models (road kit, nature pack,
// supercar, PSX phone, rigged character), lays them out in one scene, and renders with GLES 2.0.
// Controls: drag to orbit, tap to cycle camera presets (town, road gallery, forest, overview).
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_opengl3.h"
#include "aicha/glb/glb_loader.hpp"
#include "world_layout.hpp"
#include "world_model.hpp"
#include "world_renderer.hpp"
#include "world_models.inc"

namespace {

struct Preset {
    const char* name;
    glm::vec3 target;
    float distance;
    float pitch;   // radians
};
constexpr Preset kPresets[] = {
    {"town", {0.0f, 0.0f, 0.0f}, 60.0f, 0.70f},
    {"road gallery", {42.0f, 0.0f, 0.0f}, 70.0f, 0.80f},
    {"forest", {-34.0f, 0.0f, 0.0f}, 60.0f, 0.65f},
    {"overview", {0.0f, 0.0f, 0.0f}, 150.0f, 0.95f},
};
constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

SDL_Window* g_window = nullptr;
SDL_GLContext g_gl = nullptr;
std::unique_ptr<aicha::world::WorldRenderer> g_world;
aicha::world::WorldStats g_stats;
aicha::world::LayoutResult g_layout;
size_t g_models_loaded = 0;
std::vector<std::string> g_load_errors;
double g_load_ms = 0.0;
std::string g_api = "unknown";

double g_freq = 1.0;
Uint64 g_last = 0;
double g_fps_accum = 0.0;
int g_fps_frames = 0;
float g_fps = 0.0f;

int g_preset = 0;
float g_yaw = 0.6f;
float g_pitch_offset = 0.0f;
float g_auto_yaw = 0.0f;
bool g_dragging = false;
float g_drag_dx = 0.0f;

bool read_asset(const std::string& path, std::vector<uint8_t>& out) {
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) return false;
    const Sint64 size = SDL_GetIOSize(io);
    if (size <= 0) { SDL_CloseIO(io); return false; }
    out.resize(static_cast<size_t>(size));
    const size_t got = SDL_ReadIO(io, out.data(), out.size());
    SDL_CloseIO(io);
    return got == out.size();
}

void build_world() {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    const size_t count = sizeof(kWorldModelNames) / sizeof(kWorldModelNames[0]);
    aicha::glb::GlbAssetLoader loader;

    // Parse every model first: the layout needs each model's bounds before instances are placed.
    std::vector<std::string> names;
    std::vector<aicha::world::ModelBox> boxes(count);
    std::vector<aicha::glb::ModelAsset> assets(count);
    std::vector<bool> ok(count, false);
    for (size_t i = 0; i < count; ++i) {
        const std::string name = kWorldModelNames[i];
        names.push_back(name);
        std::vector<uint8_t> bytes;
        if (!read_asset("models/" + name, bytes)) {
            g_load_errors.push_back(name + ": cannot read asset");
            continue;
        }
        auto r = loader.load_from_memory(bytes.data(), bytes.size(), name);
        if (!r.ok()) {
            g_load_errors.push_back(name + ": " + r.error.format());
            continue;
        }
        boxes[i] = aicha::world::compute_model_box(r.asset);
        assets[i] = std::move(r.asset);
        ok[i] = true;
    }

    g_layout = aicha::world::build_layout(names, boxes);

    // Upload each parsed model once; remember its renderer index.
    std::vector<int> render_index(count, -1);
    for (size_t i = 0; i < count; ++i) {
        if (!ok[i]) continue;
        render_index[i] = g_world->add_model(names[i], assets[i]);
        if (render_index[i] >= 0) g_models_loaded++;
        else g_load_errors.push_back(names[i] + ": no drawable primitives");
    }
    for (const aicha::world::Placement& p : g_layout.placements) {
        const int ri = render_index[static_cast<size_t>(p.model)];
        if (ri < 0) continue;
        g_world->add_instance(ri, aicha::world::placement_matrix(p, boxes[static_cast<size_t>(p.model)]));
    }
    for (const std::string& m : g_layout.missing) g_load_errors.push_back("layout: " + m);
    g_stats = g_world->stats();
    g_load_ms = 1000.0 * static_cast<double>(SDL_GetPerformanceCounter() - t0) / g_freq;
    std::printf("world: %zu models, %zu placements, load %.1f ms\n", g_models_loaded,
                g_layout.placements.size(), g_load_ms);
}

void draw_overlay() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("AICHA ENGINE 0.4 - world", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    ImGui::Text("FPS %.1f   camera: %s", g_fps, kPresets[g_preset].name);
    ImGui::Text("API %s", g_api.c_str());
    ImGui::Separator();
    ImGui::Text("models %zu / %zu   placements %zu", g_models_loaded,
                sizeof(kWorldModelNames) / sizeof(kWorldModelNames[0]), g_layout.placements.size());
    ImGui::Text("primitives %zu (skipped %zu)   triangles %zu", g_stats.primitives_uploaded,
                g_stats.primitives_skipped, g_stats.triangles_uploaded);
    ImGui::Text("draw calls %zu   triangles drawn %zu", g_stats.draw_calls, g_stats.triangles_drawn);
    ImGui::Text("culled instances %zu   GPU bytes %.1f KB", g_stats.culled_instances, g_stats.gpu_bytes / 1024.0);
    ImGui::Text("load %.0f ms   textures not sampled: %zu materials", g_load_ms, g_stats.textured_materials);
    if (!g_load_errors.empty())
        ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "%zu load issues (first: %s)", g_load_errors.size(),
                           g_load_errors.front().c_str());
    ImGui::TextDisabled("drag: orbit   tap: next camera");
    ImGui::End();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

SDL_AppResult SDL_AppInit(void**, int, char**) {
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

    g_window = SDL_CreateWindow("AICHA ENGINE 0.4 - world", 1280, 720,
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

    g_freq = static_cast<double>(SDL_GetPerformanceFrequency());
    g_last = SDL_GetPerformanceCounter();

    g_world = std::make_unique<aicha::world::WorldRenderer>();
    if (!g_world->init()) return SDL_APP_FAILURE;
    build_world();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void*, SDL_Event* event) {
    ImGui_ImplSDL3_ProcessEvent(event);
    if (event->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_FINGER_DOWN ||
        (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.which != SDL_TOUCH_MOUSEID)) {
        g_dragging = true;
        g_drag_dx = 0.0f;
    }
    if (event->type == SDL_EVENT_FINGER_MOTION ||
        (event->type == SDL_EVENT_MOUSE_MOTION && event->motion.which != SDL_TOUCH_MOUSEID)) {
        if (g_dragging) {
            const float dx = event->type == SDL_EVENT_FINGER_MOTION ? event->tfinger.dx : event->motion.xrel;
            const float dy = event->type == SDL_EVENT_FINGER_MOTION ? event->tfinger.dy : event->motion.yrel;
            g_yaw += dx * 3.0f;
            g_pitch_offset = std::clamp(g_pitch_offset - dy * 1.5f, -0.5f, 0.5f);
            g_drag_dx += std::fabs(dx) + std::fabs(dy);
        }
    }
    if (event->type == SDL_EVENT_FINGER_UP ||
        (event->type == SDL_EVENT_MOUSE_BUTTON_UP && event->button.which != SDL_TOUCH_MOUSEID)) {
        g_dragging = false;
        if (g_drag_dx < 0.02f) g_preset = (g_preset + 1) % kPresetCount;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void*) {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float dt = static_cast<float>(static_cast<double>(now - g_last) / g_freq);
    g_last = now;
    g_fps_accum += dt;
    ++g_fps_frames;
    if (g_fps_accum >= 0.5) {
        g_fps = static_cast<float>(g_fps_frames / g_fps_accum);
        g_fps_accum = 0.0;
        g_fps_frames = 0;
    }

    // Slow automatic orbit, on top of any manual drag.
    g_auto_yaw += std::min(dt, 0.1f) * 0.05f;

    int dw = 0, dh = 0;
    SDL_GetWindowSizeInPixels(g_window, &dw, &dh);
    const Preset& preset = kPresets[g_preset];
    const float yaw = g_yaw + g_auto_yaw;
    const float pitch = std::clamp(preset.pitch + g_pitch_offset, 0.15f, 1.45f);
    const glm::vec3 eye = preset.target + glm::vec3(std::cos(pitch) * std::sin(yaw),
                                                      std::sin(pitch),
                                                      std::cos(pitch) * std::cos(yaw)) * preset.distance;
    const glm::mat4 view = glm::lookAt(eye, preset.target, glm::vec3(0.0f, 1.0f, 0.0f));
    const float aspect = dh > 0 ? static_cast<float>(dw) / static_cast<float>(dh) : 1.0f;
    const glm::mat4 proj = glm::perspective(glm::radians(50.0f), aspect, 0.5f, 800.0f);

    g_world->draw(dw, dh, view, proj, eye, 260.0f);
    g_stats = g_world->stats();
    draw_overlay();
    SDL_GL_SwapWindow(g_window);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void*, SDL_AppResult) {
    g_world.reset();
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (g_gl) SDL_GL_DestroyContext(g_gl);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
}
