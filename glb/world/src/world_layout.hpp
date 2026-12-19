#pragma once

// Deterministic layout of the prototype world. Pure math, no GL, so it runs on the host.
// Each placement puts a model's bounding-box center at (x, 0, z), rotated by yaw (radians)
// around Y, scaled uniformly, with its lowest point resting on y = 0.

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace aicha::world {

struct ModelBox {
    glm::vec3 min{0.0f};   // bounds of all primitives in model space
    glm::vec3 max{0.0f};
};

struct Placement {
    int model = -1;        // index into the names passed to build_layout
    float x = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    float scale = 1.0f;
};

struct LayoutResult {
    std::vector<Placement> placements;
    std::vector<std::string> missing;   // names the layout asked for but were not provided
    std::vector<int> use_count;         // how many placements each model index received
};

// names[i] and boxes[i] describe model i. Models are looked up by file name.
LayoutResult build_layout(const std::vector<std::string>& names, const std::vector<ModelBox>& boxes);

// Model-to-world matrix for a placement, with the bottom of the box on y = 0.
glm::mat4 placement_matrix(const Placement& p, const ModelBox& box);

} // namespace aicha::world
