#pragma once

// Touch abstraction for the prototype. The platform layer (SDL) reports finger events in pixels.
// This class decides what each finger controls, so rendering code never handles raw touches.
//  - Left-lower area: virtual joystick (move). Fixed base, movable thumb, returns to neutral.
//  - Right half: look (drag to turn). Any other touch is ignored.
// Cancelled fingers release their control exactly like a finger up.

#include <cstdint>

#include <glm/glm.hpp>

namespace aicha::cabin {

struct JoystickLayout {
    float base_radius_frac = 0.13f;     // base radius as a fraction of screen height
    float thumb_radius_frac = 0.45f;    // thumb radius relative to the base radius
    float margin_frac = 0.04f;          // distance from the screen edges
    float deadzone = 0.10f;             // inputs below this length are zero
    float zone_max_x_frac = 0.50f;      // joystick accepts touches left of this x fraction
    float zone_min_y_frac = 0.45f;      // and below this y fraction (y grows downward)
};

class TouchInput {
public:
    explicit TouchInput(JoystickLayout layout = {}) : layout_(layout) {}

    // Call when the drawable size changes (rotation, resize, DPI change).
    void set_screen(float width_px, float height_px);

    void finger_down(int64_t id, float x, float y);
    void finger_motion(int64_t id, float x, float y, float dx, float dy);
    void finger_up(int64_t id);
    void finger_cancel(int64_t id);    // same effect as up
    void reset();                      // drop all fingers (e.g. app went to background)

    // Joystick output: x = right, y = forward, length clamped to 1, zero inside the deadzone.
    glm::vec2 move() const { return move_; }
    // Look delta accumulated since the last call (pixels), then cleared.
    glm::vec2 take_look_delta();

    bool joystick_active() const { return joy_id_ >= 0; }
    glm::vec2 base_center() const { return base_center_; }
    float base_radius() const { return base_radius_; }
    glm::vec2 thumb_center() const { return thumb_center_; }
    float thumb_radius() const { return thumb_radius_; }

private:
    void update_joystick(float x, float y);
    bool in_joystick_zone(float x, float y) const;

    JoystickLayout layout_;
    float width_ = 1.0f, height_ = 1.0f;
    glm::vec2 base_center_{0.0f}, thumb_center_{0.0f};
    float base_radius_ = 1.0f, thumb_radius_ = 0.5f;
    int64_t joy_id_ = -1;
    int64_t look_id_ = -1;
    glm::vec2 last_look_{0.0f};
    glm::vec2 look_delta_{0.0f};
    glm::vec2 move_{0.0f};
};

} // namespace aicha::cabin
