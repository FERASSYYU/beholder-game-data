// Host tests for the cabin prototype's pure gameplay code (no GL, no SDL).
// Usage: cabin_tests [path/to/cabin-in-the-woods.glb]   (scene tests run only when a path is given)
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "aicha/glb/glb_loader.hpp"
#include "cabin_scene.hpp"
#include "collision.hpp"
#include "fps_controller.hpp"
#include "touch_input.hpp"
#include "world_model.hpp"

namespace {

int g_pass = 0, g_fail = 0;

void check(bool ok, const char* what) {
    if (ok) g_pass++;
    else { g_fail++; std::printf("FAIL: %s\n", what); }
}
bool near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

using aicha::cabin::Tri;
using aicha::cabin::CollisionWorld;
using aicha::cabin::FirstPersonController;
using aicha::cabin::TouchInput;

// Large flat ground at y = h covering [-50, 50]^2 (two triangles).
std::vector<Tri> flat_ground(float h) {
    const glm::vec3 a(-50, h, -50), b(50, h, -50), c(50, h, 50), d(-50, h, 50);
    return {Tri{a, b, c}, Tri{a, c, d}};
}

// Axis-aligned box wall (only its four vertical faces matter for walls), spanning x in [x0,x1], z in [z0,z1], height 3.
std::vector<Tri> wall_box(float x0, float x1, float z0, float z1) {
    std::vector<Tri> t;
    auto quad = [&](glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3) {
        t.push_back(Tri{p0, p1, p2});
        t.push_back(Tri{p0, p2, p3});
    };
    const float h = 3.0f;
    quad({x0, 0, z0}, {x1, 0, z0}, {x1, h, z0}, {x0, h, z0});   // -Z face
    quad({x0, 0, z1}, {x1, 0, z1}, {x1, h, z1}, {x0, h, z1});   // +Z face
    quad({x0, 0, z0}, {x0, 0, z1}, {x0, h, z1}, {x0, h, z0});   // -X face
    quad({x1, 0, z0}, {x1, 0, z1}, {x1, h, z1}, {x1, h, z0});   // +X face
    return t;
}

void test_collision() {
    CollisionWorld cw;
    cw.build(flat_ground(2.0f), 8.0f);
    float y = -1;
    check(cw.ground_at(0, 0, 100, y) && near(y, 2.0f, 1e-4f), "ground height on flat ground");
    check(!cw.ground_at(80, 80, 100, y), "no ground outside the mesh");
    check(!cw.ground_at(0, 0, 1.0f, y), "ground above max_y is rejected");

    // Steep triangles (vertical walls) are not walkable.
    cw.build(wall_box(-1, 1, -1, 1), 2.0f);
    check(cw.walkable_count() == 0 && cw.wall_count() > 0, "vertical faces are classified as walls");
    check(!cw.ground_at(0, 0, 100, y), "walls give no ground");

    // Push-out: a player centered 0.1 m outside a wall is pushed out to radius distance.
    cw.build(wall_box(0, 10, -10, 10), 4.0f);
    const glm::vec2 p = cw.push_out(glm::vec2(-0.1f, 0.0f), 0.0f, 0.35f, 1.75f);
    check(p.x <= -0.35f + 1e-3f, "wall push-out keeps radius from face");
    const glm::vec2 far = cw.push_out(glm::vec2(-5.0f, 0.0f), 0.0f, 0.35f, 1.75f);
    check(near(far.x, -5.0f, 1e-6f) && near(far.y, 0.0f, 1e-6f), "no push when far from walls");
    // Non-finite input is returned unchanged rather than propagated.
    const glm::vec2 nanp = cw.push_out(glm::vec2(NAN, 0.0f), 0.0f, 0.35f, 1.75f);
    check(std::isnan(nanp.x), "non-finite push_out input is passed through, not made worse");
}

void test_controller() {
    CollisionWorld flat;
    flat.build(flat_ground(0.0f), 8.0f);

    // Frame-rate independence: the same walk time at 60 and 30 FPS gives the same distance.
    FirstPersonController a, b;
    a.reset(glm::vec3(0, 0, 0), 0.0f);
    b.reset(glm::vec3(0, 0, 0), 0.0f);
    for (int i = 0; i < 60; ++i) a.update(1.0f / 60.0f, glm::vec2(0, 1), flat);
    for (int i = 0; i < 30; ++i) b.update(1.0f / 30.0f, glm::vec2(0, 1), flat);
    check(near(a.feet().z, -3.0f, 0.02f), "walking 1 s at full speed covers walk_speed meters");
    check(near(a.feet().z, b.feet().z, 0.02f), "movement is frame-rate independent (60 vs 30 FPS)");

    // Diagonal movement is clamped to walk_speed (no faster diagonals).
    FirstPersonController d;
    d.reset(glm::vec3(0, 0, 0), 0.0f);
    for (int i = 0; i < 60; ++i) d.update(1.0f / 60.0f, glm::vec2(1, 1), flat);
    const float dist = std::sqrt(d.feet().x * d.feet().x + d.feet().z * d.feet().z);
    check(near(dist, 3.0f, 0.03f), "diagonal movement is clamped to the same speed");

    // Oversized joystick input is clamped too.
    FirstPersonController big;
    big.reset(glm::vec3(0, 0, 0), 0.0f);
    big.update(0.1f, glm::vec2(5, 5), flat);
    check(glm::length(glm::vec2(big.feet().x, big.feet().z)) <= 3.0f * 0.1f + 1e-3f, "input magnitude above 1 is clamped");

    // Yaw 0 walks toward -Z; yaw pi/2 walks toward -X.
    FirstPersonController f;
    f.reset(glm::vec3(0, 0, 0), 1.5707963f);
    // Frame times are clamped to max_dt (50 ms) so a stall cannot teleport the player through walls.
    for (int i = 0; i < 10; ++i) f.update(0.05f, glm::vec2(0, 1), flat);
    check(near(f.feet().x, -1.5f, 0.05f) && near(f.feet().z, 0.0f, 0.05f), "forward follows yaw");
    FirstPersonController stall;
    stall.reset(glm::vec3(0, 0, 0), 0.0f);
    stall.update(0.5f, glm::vec2(0, 1), flat);
    check(near(stall.feet().z, -0.15f, 0.01f), "a long frame is clamped to max_dt");

    // Released joystick: no drift.
    FirstPersonController still;
    still.reset(glm::vec3(0, 0, 0), 0.7f);
    for (int i = 0; i < 120; ++i) still.update(1.0f / 60.0f, glm::vec2(0, 0), flat);
    check(near(still.feet().x, 0.0f, 1e-6f) && near(still.feet().z, 0.0f, 1e-6f), "no movement without input");

    // Ground: falling from above lands on the ground and never goes below it.
    CollisionWorld high;
    high.build(flat_ground(5.0f), 8.0f);
    FirstPersonController fall;
    fall.reset(glm::vec3(0, 20, 0), 0.0f);
    for (int i = 0; i < 300; ++i) fall.update(1.0f / 60.0f, glm::vec2(0, 0), high);
    check(near(fall.feet().y, 5.0f, 1e-3f) && fall.grounded(), "falls onto ground and stops there");

    // Steps up a small ledge automatically; does not climb a tall wall.
    CollisionWorld ledge;
    std::vector<Tri> l = flat_ground(0.0f);
    const glm::vec3 p0(0.5f, 0.3f, -50), p1(50, 0.3f, -50), p2(50, 0.3f, 50), p3(0.5f, 0.3f, 50);
    l.push_back(Tri{p0, p1, p2});
    l.push_back(Tri{p0, p2, p3});
    ledge.build(l, 8.0f);
    FirstPersonController step;
    step.reset(glm::vec3(0.0f, 0.0f, 0.0f), -1.5707963f);  // walks toward +X
    for (int i = 0; i < 90; ++i) step.update(1.0f / 60.0f, glm::vec2(0, 1), ledge);
    check(step.feet().x > 0.5f && near(step.feet().y, 0.3f, 1e-3f), "steps up a 0.3 m ledge");

    // Respawn when fallen out of the world.
    CollisionWorld none;
    none.build(std::vector<Tri>{}, 8.0f);
    FirstPersonController lost;
    lost.reset(glm::vec3(1, 0, 1), 0.0f);
    for (int i = 0; i < 4000; ++i) lost.update(1.0f / 60.0f, glm::vec2(0, 0), none);
    check(near(lost.feet().x, 1.0f, 1e-4f) && near(lost.feet().z, 1.0f, 1e-4f), "respawns at spawn after falling out of the world");

    // NaN look/move input does not corrupt the state.
    FirstPersonController nan;
    nan.reset(glm::vec3(0, 0, 0), 0.0f);
    nan.look(NAN, NAN);
    nan.update(0.1f, glm::vec2(NAN, NAN), flat);
    check(std::isfinite(nan.feet().x) && std::isfinite(nan.yaw()), "NaN input is ignored");

    // Pitch is clamped.
    FirstPersonController pitch;
    pitch.reset(glm::vec3(0, 0, 0), 0.0f);
    pitch.look(0.0f, 10.0f);
    check(pitch.pitch() <= pitch.config().max_pitch + 1e-6f, "pitch is clamped");
}

void test_wall_blocks_walk() {
    CollisionWorld cw;
    std::vector<Tri> t = flat_ground(0.0f);
    const std::vector<Tri> w = wall_box(-1.0f, 1.0f, -10.0f, -2.0f);
    t.insert(t.end(), w.begin(), w.end());
    cw.build(t, 4.0f);
    FirstPersonController c;
    c.reset(glm::vec3(0, 0, 0), 0.0f);   // walks toward -Z into the wall
    for (int i = 0; i < 300; ++i) c.update(1.0f / 60.0f, glm::vec2(0, 1), cw);
    check(c.feet().z > -2.0f - 0.35f - 1e-3f, "player stops at the wall, not inside it");
}

void test_touch() {
    TouchInput t;
    t.set_screen(1280, 720);
    const glm::vec2 base = t.base_center();
    check(base.x < 1280 * 0.25f && base.y > 720 * 0.6f, "joystick base is in the lower-left");

    t.finger_down(1, base.x, base.y);   // touch in the center of the base
    check(glm::length(t.move()) < 1e-6f, "touch at the center gives zero input");
    t.finger_motion(1, base.x + t.base_radius(), base.y, 0, 0);   // full right
    glm::vec2 m = t.move();
    check(near(m.x, 1.0f, 1e-3f) && near(m.y, 0.0f, 1e-3f), "full right deflection gives x = 1");
    t.finger_motion(1, base.x, base.y - t.base_radius(), 0, 0);   // full up (screen y smaller)
    m = t.move();
    check(near(m.y, 1.0f, 1e-3f) && near(m.x, 0.0f, 1e-3f), "up on screen is forward (+y)");
    t.finger_motion(1, base.x + 1000, base.y + 1000, 0, 0);   // far away: clamped to 1
    check(glm::length(t.move()) <= 1.0f + 1e-5f, "deflection is clamped to unit length");
    t.finger_motion(1, base.x + t.base_radius() * 0.7f, base.y + t.base_radius() * 0.7f, 0, 0);
    m = t.move();
    check(near(glm::length(m), 1.0f, 0.02f) && m.x > 0.5f && m.y < -0.5f, "diagonal input has unit length");

    t.finger_up(1);
    check(glm::length(t.move()) < 1e-6f && !t.joystick_active(), "release returns to neutral");

    // Cancel behaves like up.
    t.finger_down(2, base.x + 20, base.y);
    t.finger_cancel(2);
    check(glm::length(t.move()) < 1e-6f && !t.joystick_active(), "cancelled touch releases the joystick");

    // A second finger in the joystick zone does not steal it.
    t.finger_down(3, base.x + 10, base.y);
    t.finger_down(4, base.x - 10, base.y);
    check(t.joystick_active(), "first finger keeps the joystick");
    t.finger_up(4);
    check(t.joystick_active(), "other finger lifting leaves the joystick alone");
    t.finger_up(3);

    // Touches outside the zone (upper-left) do nothing to the joystick.
    t.finger_down(5, 100, 100);
    check(!t.joystick_active(), "upper-left touch does not start the joystick");
    t.finger_up(5);

    // Right half drives look; the look delta is consumed once.
    t.finger_down(6, 900, 300);
    t.finger_motion(6, 920, 310, 20, 10);
    const glm::vec2 look = t.take_look_delta();
    check(near(look.x, 20.0f, 1e-4f) && near(look.y, 10.0f, 1e-4f), "right-side drag produces look delta");
    check(glm::length(t.take_look_delta()) < 1e-6f, "look delta is cleared after reading");
    t.finger_up(6);

    // Rotation: a new size recomputes the joystick in place (still lower-left, scaled).
    t.set_screen(720, 1280);   // portrait
    const glm::vec2 pb = t.base_center();
    check(pb.x < 720 * 0.4f && pb.y > 1280 * 0.6f, "joystick stays lower-left after rotation");

    // Reset drops every finger.
    t.finger_down(7, pb.x, pb.y);
    t.reset();
    check(!t.joystick_active() && glm::length(t.move()) < 1e-6f, "reset drops the joystick finger");
}

void test_scene(const std::string& glb_path) {
    auto r = aicha::glb::GlbAssetLoader().load_from_file(glb_path);
    check(r.ok(), "cabin GLB loads with the existing reader");
    if (!r.ok()) return;
    const auto flat = aicha::world::flatten_model(r.asset);
    check(flat.size() >= 60, "cabin scene has all of its primitives");
    const auto tris = aicha::cabin::collision_triangles(flat);
    CollisionWorld cw;
    cw.build(tris, 8.0f);
    check(cw.walkable_count() > 10000, "cabin ground has many walkable triangles");

    // Spawn near the clearing center, facing the cabin.
    const auto sp = aicha::cabin::find_spawn(cw, glm::vec2(0.0f, 4.0f), glm::vec2(-12.0f, -2.0f), cw.bounds_max().y);
    check(sp.ground_found, "spawn point stands on ground");
    check(near(sp.feet.y, 12.78f, 0.1f), "spawn height matches the clearing ground");

    FirstPersonController pc;
    pc.reset(sp.feet, sp.yaw);
    float min_y = 1e9f, max_y = -1e9f;
    for (int i = 0; i < 600; ++i) {   // 10 s of walking forward
        pc.update(1.0f / 60.0f, glm::vec2(0.0f, 1.0f), cw);
        min_y = std::min(min_y, pc.feet().y);
        max_y = std::max(max_y, pc.feet().y);
    }
    check(min_y > 0.0f, "walking through the scene never drops below the terrain");
    std::printf("scene walk: feet=(%.1f, %.2f, %.1f) height range %.2f..%.2f\n",
                pc.feet().x, pc.feet().y, pc.feet().z, min_y, max_y);
}

} // namespace

int main(int argc, char** argv) {
    test_collision();
    test_controller();
    test_wall_blocks_walk();
    test_touch();
    if (argc > 1) test_scene(argv[1]);
    else std::printf("scene tests skipped (no GLB path given)\n");
    std::printf("cabin tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
