#include "cabin_scene.hpp"

#include <cmath>

namespace aicha::cabin {

std::vector<Tri> collision_triangles(const std::vector<aicha::world::FlatPrimitive>& flat) {
    std::vector<Tri> out;
    for (const aicha::world::FlatPrimitive& fp : flat) {
        if (fp.alpha_mode == 2) continue;   // blended (water) surfaces are not walkable
        const aicha::glb::MeshPrimitive& prim = *fp.prim;
        if (prim.topology != aicha::glb::PrimitiveTopology::Triangles) continue;
        const auto& vs = prim.vertices;
        auto wp = [&](uint32_t i) { return glm::vec3(fp.local * glm::vec4(vs[i].position, 1.0f)); };
        if (!prim.indices_u32.empty()) {
            const auto& idx = prim.indices_u32;
            for (size_t i = 0; i + 2 < idx.size(); i += 3) {
                if (idx[i] >= vs.size() || idx[i + 1] >= vs.size() || idx[i + 2] >= vs.size()) continue;
                out.push_back(Tri{wp(idx[i]), wp(idx[i + 1]), wp(idx[i + 2])});
            }
        } else {
            for (size_t i = 0; i + 2 < vs.size(); i += 3)
                out.push_back(Tri{wp(static_cast<uint32_t>(i)), wp(static_cast<uint32_t>(i + 1)), wp(static_cast<uint32_t>(i + 2))});
        }
    }
    return out;
}

SpawnPose find_spawn(const CollisionWorld& world, glm::vec2 xz, glm::vec2 look_at, float search_top_y) {
    SpawnPose p;
    float y = 0.0f;
    if (world.ground_at(xz.x, xz.y, search_top_y, y)) {
        p.feet = glm::vec3(xz.x, y, xz.y);
        p.ground_found = true;
    } else {
        p.feet = glm::vec3(xz.x, search_top_y, xz.y);
    }
    const glm::vec2 d = look_at - xz;
    // Controller convention: forward = (-sin(yaw), -cos(yaw)) in XZ.
    p.yaw = (glm::length(d) > 1e-6f) ? std::atan2(-d.x, -d.y) : 0.0f;
    return p;
}

} // namespace aicha::cabin
