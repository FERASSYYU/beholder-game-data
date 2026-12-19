#pragma once

// Model flattening and bounds. Pure C++ (no GL) so it can be checked on the host.

#include <vector>

#include <glm/glm.hpp>

#include "aicha/glb/glb_types.hpp"
#include "world_layout.hpp"

namespace aicha::world {

struct FlatPrimitive {
    const aicha::glb::MeshPrimitive* prim = nullptr;
    glm::mat4 local{1.0f};       // node transforms from the model root down to the mesh
    float color[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    bool has_base_texture = false;
};

// Walks the default scene (or every mesh when there is no scene) and returns each mesh
// primitive with its accumulated transform. Node cycles and bad indices are ignored.
std::vector<FlatPrimitive> flatten_model(const aicha::glb::ModelAsset& asset);

// Bounds of all flattened primitives, with node transforms applied to the vertices.
ModelBox compute_model_box(const aicha::glb::ModelAsset& asset);

} // namespace aicha::world
