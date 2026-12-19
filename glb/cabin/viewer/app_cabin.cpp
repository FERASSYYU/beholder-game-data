// AICHA ENGINE 0.5 - Cabin in the Woods prototype (first-person, touch controls, GLES 2.0).
// The environment is the downloaded GLB "Cabin in the Woods", loaded with the existing GLB reader.
// Controls: left-lower joystick walks, drag on the right half to look around.
// This build is silent: audio is not initialized.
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
#include "cabin_renderer.hpp"
#include "cabin_scene.hpp"
#include "collision.hpp"
#include "fps_controller.hpp"
#include "touch_input.hpp"
#include "world_model.hpp"

namespace {

constexpr const char* kCabinAsset = "models/cabin-in-the-woods.glb";
constexpr float kLookRadPerPx = 0.0045f;
constexpr float kFovYDegrees = 60.0f;
constexpr float kNearPlane = 0.1f;
constexpr float kFarPlane = 400.0f;
constexpr float kDrawDistance = 300.0f;
constexpr glm::vec2 kSpawnXZ(0.0f, 4.0f);     // center of the clearing, south of the cabin
constexpr glm::vec2 kLookAtXZ(-12.0f, -2.0f); // the cabin

SDL_Window* g_window = nullptr;
SDL_GLContext g_gl = nullptr;
std::string g_api = "unknown";

// The raw GLB stays in memory so GPU resources can be rebuilt after a context loss.
std::vector<uint8_t> g_glb_bytes;
std::unique_ptr<aicha::cabin::CabinRenderer> g_renderer;
aicha::cabin::CollisionWorld g_collision;
aicha::cabin::SpawnPose g_spawn;
aicha::cabin::FirstPersonController g_player;
aicha::cabin::TouchInput g_touch;
aicha::cabin::Lighting g_light;
aicha::cabin::RenderStats g_rstats;
double g_load_ms = 0.0;
size_t g_flat_count = 0;
size_t g_collision_bytes = 0;
std::string g_load_error;
bool g_paused = false;
bool g_gpu_ready = false;
int g_logical_w = 1, g_logical_h = 1;
int g_drawable_w = 1, g_drawable_h = 1;

double g_freq = 1.0;
Uint64 g_last = 0;
static constexpr int kFrameHistory = 300;
float g_frame_ms[kFrameHistory] = {0};
int g_frame_index = 0;
int g_frame_count = 0;
float g_fps = 0.0f;
float g_avg_ms = 0.0f;
float g_worst_ms = 0.0f;

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) return false;
    const Sint64 size = SDL_GetIOSize(io);
    if (size <= 0) { SDL_CloseIO(io); return false; }
    out.resize(static_cast<size_t>(size));
    const size_t got = SDL_ReadIO(io, out.data(), out.size());
    SDL_CloseIO(io);
    return got == out.size();
}

// Parses the GLB, builds collision (once) and uploads the GPU data. The parsed asset is freed afterwards.
bool load_gpu_scene(bool build_collision) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    aicha::glb::GlbAssetLoader loader;
    auto r = loader.load_from_memory(g_glb_bytes.data(), g_glb_bytes.size(), "cabin-in-the-woods.glb");
    if (!r.ok()) {
        g_load_error = "GLB load failed: " + r.error.format();
        return false;
    }
    auto asset = std::make_unique<aicha::glb::ModelAsset>(std::move(r.asset));
    const std::vector<aicha::world::FlatPrimitive> flat = aicha::world::flatten_model(*asset);
    g_flat_count = flat.size();

    if (build_collision) {
        const std::vector<aicha::cabin::Tri> tris = aicha::cabin::collision_triangles(flat);
        g_collision.build(tris, 8.0f);
        g_collision_bytes = g_collision.triangle_count() * 64 + g_collision.grid_entries() * 4;
        g_spawn = aicha::cabin::find_spawn(g_collision, kSpawnXZ, kLookAtXZ, g_collision.bounds_max().y);
        g_player.reset(g_spawn.feet, g_spawn.yaw);
        if (!g_spawn.ground_found) g_load_error = "spawn point has no ground under it";
    }

    if (!g_renderer) g_renderer = std::make_unique<aicha::cabin::CabinRenderer>();
    if (!g_renderer->init() || !g_renderer->upload(*asset, flat)) {
        g_load_error = "GPU upload failed";
        return false;
    }
    g_rstats = g_renderer->stats();
    g_gpu_ready = true;
    g_load_ms = 1000.0 * static_cast<double>(SDL_GetPerformanceCounter() - t0) / g_freq;
    std::printf("cabin: loaded in %.1f ms, draw items %zu, unique prims %zu, textures %zu\n",
                g_load_ms, g_flat_count, g_rstats.unique_primitives, g_rstats.textures);
    return true;
}

// After the app resumes, GL names may no longer exist (context loss). Rebuild from the kept GLB.
void check_gl_after_resume() {
    if (!g_renderer || !g_gpu_ready) return;
    if (g_renderer->gl_objects_valid()) return;
    std::printf("cabin: GL objects lost, rebuilding from the kept GLB\n");
    g_renderer->forget_gl_handles();
    g_gpu_ready = false;
    load_gpu_scene(false);
}

void draw_joystick_overlay() {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const glm::vec2 b = g_touch.base_center();
    const glm::vec2 t = g_touch.thumb_center();
    const float br = g_touch.base_radius();
    const float tr = g_touch.thumb_radius();
    dl->AddCircleFilled(ImVec2(b.x, b.y), br, IM_COL32(20, 20, 20, 90), 48);
    dl->AddCircle(ImVec2(b.x, b.y), br, IM_COL32(230, 230, 230, 200), 48, 2.0f);
    dl->AddCircleFilled(ImVec2(t.x, t.y), tr, g_touch.joystick_active() ? IM_COL32(255, 255, 255, 180)
                                                                         : IM_COL32(200, 200, 200, 110), 32);
}

void draw_overlay() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    draw_joystick_overlay();
    ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("AICHA ENGINE 0.5 - Cabin in the Woods", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    ImGui::Text("FPS %.1f   frame %.1f ms (avg %.1f, worst %.1f)", g_fps, g_frame_count ? g_frame_ms[(g_frame_index + kFrameHistory - 1) % kFrameHistory] : 0.0f, g_avg_ms, g_worst_ms);
    ImGui::Text("API %s", g_api.c_str());
    ImGui::Separator();
    ImGui::Text("draw calls %zu   triangles drawn %zu   culled %zu", g_rstats.draw_calls, g_rstats.triangles_per_frame, g_rstats.culled);
    ImGui::Text("items %zu   unique prims %zu   unique tris %zu   unique verts %zu", g_rstats.draw_items,
                g_rstats.unique_primitives, g_rstats.triangles, g_rstats.vertices);
    ImGui::Text("textures %zu   texture MB %.1f   geometry KB %.0f", g_rstats.textures,
                g_rstats.texture_bytes / 1048576.0, g_rstats.vertex_index_bytes / 1024.0);
    ImGui::Text("GLB load %.0f ms   collision tris %zu (CPU ~%.1f MB)", g_load_ms, g_collision.triangle_count(),
                g_collision_bytes / 1048576.0);
    const glm::vec3 f = g_player.feet();
    ImGui::Text("feet (%.1f, %.2f, %.1f)   yaw %.2f   grounded %s", f.x, f.y, f.z, g_player.yaw(),
                g_player.grounded() ? "yes" : "no");
    ImGui::Text("joystick %s  move (%.2f, %.2f)", g_touch.joystick_active() ? "active" : "idle",
                g_touch.move().x, g_touch.move().y);
    if (g_paused) ImGui::TextColored(ImVec4(1.f, 0.9f, 0.4f, 1.f), "paused (app in background)");
    if (!g_load_error.empty()) ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "%s", g_load_error.c_str());
    ImGui::End();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

SDL_AppResult SDL_AppInit(void**, int, char**) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    // Video and events only. No audio subsystem: this prototype is silent.
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::printf("SDL_Init failed: %s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    g_window = SDL_CreateWindow("AICHA ENGINE 0.5 - Cabin", 1280, 720,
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

    SDL_GetWindowSize(g_window, &g_logical_w, &g_logical_h);
    SDL_GetWindowSizeInPixels(g_window, &g_drawable_w, &g_drawable_h);
    g_touch.set_screen(static_cast<float>(g_logical_w), static_cast<float>(g_logical_h));

    g_freq = static_cast<double>(SDL_GetPerformanceFrequency());
    g_last = SDL_GetPerformanceCounter();

    if (!read_file(kCabinAsset, g_glb_bytes)) {
        g_load_error = std::string("cannot read ") + kCabinAsset;
        return SDL_APP_CONTINUE;
    }
    if (!load_gpu_scene(true)) std::printf("cabin: %s\n", g_load_error.c_str());
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void*, SDL_Event* event) {
    ImGui_ImplSDL3_ProcessEvent(event);
    switch (event->type) {
        case SDL_EVENT_QUIT:
            return SDL_APP_SUCCESS;
        case SDL_EVENT_FINGER_DOWN:
            g_touch.finger_down(static_cast<int64_t>(event->tfinger.fingerID),
                                event->tfinger.x * g_logical_w, event->tfinger.y * g_logical_h);
            break;
        case SDL_EVENT_FINGER_MOTION:
            g_touch.finger_motion(static_cast<int64_t>(event->tfinger.fingerID),
                                  event->tfinger.x * g_logical_w, event->tfinger.y * g_logical_h,
                                  event->tfinger.dx * g_logical_w, event->tfinger.dy * g_logical_h);
            break;
        case SDL_EVENT_FINGER_UP:
            g_touch.finger_up(static_cast<int64_t>(event->tfinger.fingerID));
            break;
        case SDL_EVENT_FINGER_CANCELED:
            g_touch.finger_cancel(static_cast<int64_t>(event->tfinger.fingerID));
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
            // Rotation or resize: recompute the joystick layout for the new screen.
            SDL_GetWindowSize(g_window, &g_logical_w, &g_logical_h);
            g_touch.set_screen(static_cast<float>(g_logical_w), static_cast<float>(g_logical_h));
            break;
        case SDL_EVENT_DID_ENTER_BACKGROUND:
            g_paused = true;
            g_touch.reset();
            break;
        case SDL_EVENT_WILL_ENTER_FOREGROUND:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            g_paused = false;
            g_last = SDL_GetPerformanceCounter();   // no large catch-up step after resume
            g_touch.reset();
            check_gl_after_resume();
            break;
        default:
            break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void*) {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float dt = static_cast<float>(static_cast<double>(now - g_last) / g_freq);
    g_last = now;
    if (g_paused) return SDL_APP_CONTINUE;

    // Frame statistics over the last kFrameHistory frames.
    const float frame_ms = dt * 1000.0f;
    g_frame_ms[g_frame_index] = frame_ms;
    g_frame_index = (g_frame_index + 1) % kFrameHistory;
    g_frame_count = std::min(g_frame_count + 1, kFrameHistory);
    float sum = 0.0f, worst = 0.0f;
    for (int i = 0; i < g_frame_count; ++i) { sum += g_frame_ms[i]; worst = std::max(worst, g_frame_ms[i]); }
    g_avg_ms = sum / static_cast<float>(std::max(g_frame_count, 1));
    g_worst_ms = worst;
    g_fps = g_avg_ms > 0.0f ? 1000.0f / g_avg_ms : 0.0f;

    // Input -> camera -> collision. Look uses the right-half drag.
    const glm::vec2 look = g_touch.take_look_delta();
    g_player.look(-look.x * kLookRadPerPx, -look.y * kLookRadPerPx);
    g_player.update(std::min(dt, 0.1f), g_touch.move(), g_collision);

    SDL_GetWindowSizeInPixels(g_window, &g_drawable_w, &g_drawable_h);
    if (g_drawable_w <= 0 || g_drawable_h <= 0) return SDL_APP_CONTINUE;
    const float aspect = static_cast<float>(g_drawable_w) / static_cast<float>(g_drawable_h);
    const glm::mat4 view = g_player.view_matrix();
    const glm::mat4 proj = glm::perspective(glm::radians(kFovYDegrees), aspect, kNearPlane, kFarPlane);

    if (g_gpu_ready && g_renderer) {
        g_renderer->draw(view, proj, g_player.eye(), g_drawable_w, g_drawable_h, g_light, kDrawDistance);
        g_rstats = g_renderer->stats();
    }
    draw_overlay();
    SDL_GL_SwapWindow(g_window);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void*, SDL_AppResult) {
    g_renderer.reset();
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (g_gl) SDL_GL_DestroyContext(g_gl);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
}
