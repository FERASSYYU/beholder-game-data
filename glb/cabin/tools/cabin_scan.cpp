// Host scan of the cabin asset: collision statistics, node names, and ground samples.
#include <cstdio>
#include <string>
#include <vector>

#include "aicha/glb/glb_loader.hpp"
#include "collision.hpp"
#include "world_model.hpp"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    auto r = aicha::glb::GlbAssetLoader().load_from_file(argv[1]);
    if (!r.ok()) { std::printf("load failed: %s\n", r.error.format().c_str()); return 1; }
    std::printf("nodes with names (first 40):\n");
    int shown = 0;
    for (size_t i = 0; i < r.asset.nodes.size() && shown < 40; ++i) {
        if (!r.asset.nodes[i].name.empty()) {
            const auto& t = r.asset.nodes[i].translation;
            std::printf("  [%zu] %-28s mesh=%d t=(%.1f,%.1f,%.1f) s=(%.2f,%.2f,%.2f)\n", i,
                        r.asset.nodes[i].name.c_str(), r.asset.nodes[i].mesh_index, t.x, t.y, t.z,
                        r.asset.nodes[i].scale.x, r.asset.nodes[i].scale.y, r.asset.nodes[i].scale.z);
            shown++;
        }
    }
    std::vector<aicha::cabin::Tri> tris;
    for (const auto& fp : aicha::world::flatten_model(r.asset)) {
        if (fp.alpha_mode == 2) continue;  // blended surfaces (water) are not walkable
        const auto& idx = fp.prim->indices_u32;
        const auto& vs = fp.prim->vertices;
        auto wp = [&](uint32_t i) { return glm::vec3(fp.local * glm::vec4(vs[i].position, 1.0f)); };
        if (idx.empty()) {
            for (size_t i = 0; i + 2 < vs.size(); i += 3) tris.push_back({wp(i), wp(i + 1), wp(i + 2)});
        } else {
            for (size_t i = 0; i + 2 < idx.size(); i += 3) tris.push_back({wp(idx[i]), wp(idx[i + 1]), wp(idx[i + 2])});
        }
    }
    aicha::cabin::CollisionWorld cw;
    cw.build(tris, 8.0f);
    std::printf("tris=%zu walkable=%zu walls=%zu grid_entries=%zu\n", cw.triangle_count(), cw.walkable_count(),
                cw.wall_count(), cw.grid_entries());
    std::printf("bounds min=(%.1f,%.1f,%.1f) max=(%.1f,%.1f,%.1f)\n", cw.bounds_min().x, cw.bounds_min().y,
                cw.bounds_min().z, cw.bounds_max().x, cw.bounds_max().y, cw.bounds_max().z);
    const float cands[][2] = {{0,0},{-1,9},{1.2f,10.4f},{-12,-2},{-4,4},{4,4},{-6,0},{0,-6},{-20,0},{6,-6}};
    for (auto& c : cands) {
        float y = -1; bool ok = cw.ground_at(c[0], c[1], 1e9f, y);
        std::printf("cand (%.1f,%.1f) ground=%s y=%.2f\n", c[0], c[1], ok ? "yes" : "no", y);
    }
    // Ground heights on a coarse grid, to see the terrain height range.
    float lo = 1e9f, hi = -1e9f; int hits = 0, total = 0;
    for (float z = cw.bounds_min().z; z <= cw.bounds_max().z; z += 5.0f)
        for (float x = cw.bounds_min().x; x <= cw.bounds_max().x; x += 5.0f) {
            total++;
            float y;
            if (cw.ground_at(x, z, 1e9f, y)) { hits++; lo = std::min(lo, y); hi = std::max(hi, y); }
        }
    std::printf("ground samples hit=%d/%d height range %.2f .. %.2f\n", hits, total, lo, hi);
    return 0;
}
