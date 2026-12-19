#pragma once

// First-person controller: yaw/pitch look, joystick-driven walking, ground and wall collision.
// Pure logic (no GL, no SDL). Movement is delta-time based and substepped so that a single
// frame cannot tunnel through thin walls.

#include <glm/glm.hpp>

#include "collision.hpp"

namespace aicha::cabin {

struct ControllerConfig {
    float eye_height = 1.65f;        // camera above the feet, meters
    float radius = 0.35f;            // body radius for wall collision
    float body_height = 1.75f;
    float walk_speed = 3.0f;         // m/s at full joystick deflection
    float step_height = 0.45f;       // steps up to this height are taken automatically
    float gravity = 18.0f;           // m/s^2
    float max_dt = 0.05f;            // larger frame times are clamped (no big jumps)
    float max_substep = 0.10f;       // meters per collision substep
    float min_pitch = -1.3f;         // radians, looking down
    float max_pitch = 1.3f;          // radians, looking up
    float fall_reset_y = -40.0f;     // below this height, respawn
};

class FirstPersonController {
public:
    explicit FirstPersonController(ControllerConfig cfg = {}) : cfg_(cfg) {}

    // Places the player with feet at spawn and looks along yaw (0 looks toward -Z).
    void reset(glm::vec3 spawn_feet, float yaw);

    // move: x = strafe right, y = forward, each in [-1, 1]. Magnitude is clamped to 1.
    void update(float dt, glm::vec2 move, const CollisionWorld& world);

    // Look input in radians (already scaled by sensitivity).
    void look(float dyaw, float dpitch);

    glm::vec3 feet() const { return feet_; }
    glm::vec3 eye() const { return feet_ + glm::vec3(0.0f, cfg_.eye_height, 0.0f); }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    bool grounded() const { return grounded_; }
    const ControllerConfig& config() const { return cfg_; }
    glm::mat4 view_matrix() const;

private:
    ControllerConfig cfg_;
    glm::vec3 spawn_{0.0f};
    float spawn_yaw_ = 0.0f;
    glm::vec3 feet_{0.0f};
    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
    float vy_ = 0.0f;
    bool grounded_ = false;
};

} // namespace aicha::cabin
