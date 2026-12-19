#include "touch_input.hpp"

#include <algorithm>
#include <cmath>

namespace aicha::cabin {

void TouchInput::set_screen(float width_px, float height_px) {
    width_ = std::max(width_px, 1.0f);
    height_ = std::max(height_px, 1.0f);
    base_radius_ = layout_.base_radius_frac * height_;
    thumb_radius_ = base_radius_ * layout_.thumb_radius_frac;
    const float margin = layout_.margin_frac * height_;
    base_center_ = glm::vec2(margin + base_radius_, height_ - margin - base_radius_);
    thumb_center_ = base_center_;
}

bool TouchInput::in_joystick_zone(float x, float y) const {
    return x < width_ * layout_.zone_max_x_frac && y > height_ * layout_.zone_min_y_frac;
}

void TouchInput::update_joystick(float x, float y) {
    glm::vec2 offset(x - base_center_.x, y - base_center_.y);
    const float len = glm::length(offset);
    if (len > base_radius_) offset *= base_radius_ / len;    // thumb stays inside the base
    thumb_center_ = base_center_ + offset;

    glm::vec2 v = offset / base_radius_;                     // [-1, 1] range
    v.y = -v.y;                                              // screen y grows downward
    const float vl = glm::length(v);
    if (vl < layout_.deadzone) {
        move_ = glm::vec2(0.0f);
    } else {
        // Rescale so the output starts at 0 after the deadzone and reaches 1 at full deflection.
        const float scaled = std::min((vl - layout_.deadzone) / (1.0f - layout_.deadzone), 1.0f);
        move_ = v / vl * scaled;
    }
}

void TouchInput::finger_down(int64_t id, float x, float y) {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    if (joy_id_ < 0 && in_joystick_zone(x, y)) {
        joy_id_ = id;
        update_joystick(x, y);
        return;
    }
    if (look_id_ < 0 && x >= width_ * 0.5f) {
        look_id_ = id;
        last_look_ = glm::vec2(x, y);
    }
}

void TouchInput::finger_motion(int64_t id, float x, float y, float dx, float dy) {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    if (id == joy_id_) update_joystick(x, y);
    if (id == look_id_) {
        if (std::isfinite(dx) && std::isfinite(dy)) look_delta_ += glm::vec2(dx, dy);
        last_look_ = glm::vec2(x, y);
    }
}

void TouchInput::finger_up(int64_t id) {
    if (id == joy_id_) {
        joy_id_ = -1;
        thumb_center_ = base_center_;
        move_ = glm::vec2(0.0f);
    }
    if (id == look_id_) look_id_ = -1;
}

void TouchInput::finger_cancel(int64_t id) {
    finger_up(id);
}

void TouchInput::reset() {
    joy_id_ = -1;
    look_id_ = -1;
    thumb_center_ = base_center_;
    move_ = glm::vec2(0.0f);
    look_delta_ = glm::vec2(0.0f);
}

glm::vec2 TouchInput::take_look_delta() {
    const glm::vec2 d = look_delta_;
    look_delta_ = glm::vec2(0.0f);
    return d;
}

} // namespace aicha::cabin
