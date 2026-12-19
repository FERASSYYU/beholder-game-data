#pragma once

// Scene helpers that connect the loaded GLB to the pure gameplay code.

#include <vector>

#include <glm/glm.hpp>

#include "collision.hpp"
#include "world_model.hpp"

namespace aicha::cabin {

struct SpawnPose {
    glm::vec3 feet{0.0f};
    float yaw = 0.0f;
    bool ground_found = false;
};

// Collision triangles in world space for every drawn primitive except blended surfaces (water),
// which are rendered translucent and must not be walkable.
std::vector<Tri> collision_triangles(const std::vector<aicha::world::FlatPrimitive>& flat);

// Spawn at xz, standing on the ground, facing look_at (both in world XZ).
SpawnPose find_spawn(const CollisionWorld& world, glm::vec2 xz, glm::vec2 look_at, float search_top_y);

} // namespace aicha::cabin
