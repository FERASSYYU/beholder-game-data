#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace aicha::cabin {

namespace {

bool finite(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

void FirstPersonController::reset(glm::vec3 spawn_feet, float yaw) {
    spawn_ = spawn_feet;
    spawn_yaw_ = yaw;
    feet_ = spawn_feet;
    yaw_ = yaw;
    pitch_ = 0.0f;
    vy_ = 0.0f;
    grounded_ = false;
}

void FirstPersonController::look(float dyaw, float dpitch) {
    if (!std::isfinite(dyaw) || !std::isfinite(dpitch)) return;
    yaw_ = std::fmod(yaw_ + dyaw, 6.2831853f);
    pitch_ = std::clamp(pitch_ + dpitch, cfg_.min_pitch, cfg_.max_pitch);
}

void FirstPersonController::update(float dt, glm::vec2 move, const CollisionWorld& world) {
    // Invalid state guard: return to spawn rather than propagate NaN.
    if (!finite(feet_) || !std::isfinite(yaw_) || !std::isfinite(pitch_)) {
        reset(spawn_, spawn_yaw_);
    }
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    dt = std::min(dt, cfg_.max_dt);

    if (!std::isfinite(move.x) || !std::isfinite(move.y)) move = glm::vec2(0.0f);
    const float mag = glm::length(move);
    if (mag > 1.0f) move /= mag;

    // Yaw 0 looks toward -Z. Forward and right are the horizontal basis for the current yaw.
    const glm::vec3 forward(-std::sin(yaw_), 0.0f, -std::cos(yaw_));
    const glm::vec3 right(std::cos(yaw_), 0.0f, -std::sin(yaw_));
    const glm::vec3 desired = (right * move.x + forward * move.y) * cfg_.walk_speed;
    const glm::vec3 step = desired * dt;

    // Horizontal movement in substeps, with wall push-out after each substep.
    const float dist = glm::length(glm::vec2(step.x, step.z));
    const int substeps = std::max(1, static_cast<int>(std::ceil(dist / cfg_.max_substep)));
    for (int i = 0; i < substeps; ++i) {
        feet_.x += step.x / substeps;
        feet_.z += step.z / substeps;
        const glm::vec2 fixed = world.push_out(glm::vec2(feet_.x, feet_.z), feet_.y, cfg_.radius, cfg_.body_height);
        feet_.x = fixed.x;
        feet_.z = fixed.y;
    }

    // Vertical: snap to walkable ground within step height, otherwise fall under gravity.
    float ground = 0.0f;
    const bool has_ground = world.ground_at(feet_.x, feet_.z, feet_.y + cfg_.step_height, ground);
    if (has_ground && vy_ <= 0.0f && feet_.y - ground <= cfg_.step_height) {
        feet_.y = ground;
        vy_ = 0.0f;
        grounded_ = true;
    } else {
        grounded_ = false;
        vy_ -= cfg_.gravity * dt;
        feet_.y += vy_ * dt;
        float land_height = 0.0f;
        if (world.ground_at(feet_.x, feet_.z, feet_.y + 0.01f, land_height) && feet_.y <= land_height) {
            feet_.y = land_height;
            vy_ = 0.0f;
            grounded_ = true;
        }
    }

    if (feet_.y < cfg_.fall_reset_y) reset(spawn_, spawn_yaw_);
}

glm::mat4 FirstPersonController::view_matrix() const {
    // Build the camera basis from yaw and pitch directly. This keeps the horizon level.
    const glm::vec3 e = eye();
    const glm::vec3 dir(-std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), -std::cos(yaw_) * std::cos(pitch_));
    return glm::lookAt(e, e + dir, glm::vec3(0.0f, 1.0f, 0.0f));
}

} // namespace aicha::cabin
