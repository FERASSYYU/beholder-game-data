// Host report for the cabin asset: counts, memory estimates and parse time (no GL).
#include <chrono>
#include <cstdio>
#include <set>
#include <fstream>
#include <iterator>
#include <vector>

#include "aicha/glb/glb_loader.hpp"
#include "cabin_scene.hpp"
#include "collision.hpp"
#include "world_model.hpp"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    const auto t0 = std::chrono::steady_clock::now();
    auto r = aicha::glb::GlbAssetLoader().load_from_memory(bytes.data(), bytes.size(), "cabin.glb");
    const double parse_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!r.ok()) { std::printf("load failed\n"); return 1; }

    const auto flat = aicha::world::flatten_model(r.asset);
    std::set<const aicha::glb::MeshPrimitive*> unique;
    size_t unique_verts = 0, unique_tris = 0, draw_tris = 0, blended = 0, textured_draws = 0;
    for (const auto& fp : flat) {
        if (unique.insert(fp.prim).second) {
            unique_verts += fp.prim->vertices.size();
            unique_tris += (fp.prim->indices_u32.empty() ? fp.prim->vertices.size() : fp.prim->indices_u32.size()) / 3;
        }
        draw_tris += (fp.prim->indices_u32.empty() ? fp.prim->vertices.size() : fp.prim->indices_u32.size()) / 3;
        if (fp.alpha_mode == 2) blended++;
        if (fp.base_texture >= 0) textured_draws++;
    }
    size_t tex_pixels_bytes = 0, tex_mip_bytes = 0;
    size_t used_textures = 0;
    for (const auto& im : r.asset.images) tex_pixels_bytes += static_cast<size_t>(im.width) * im.height * 4;
    for (const auto& im : r.asset.images) {
        const bool pow2 = (im.width & (im.width - 1)) == 0 && (im.height & (im.height - 1)) == 0;
        tex_mip_bytes += static_cast<size_t>(im.width) * im.height * 4 * (pow2 ? 4 : 1) / (pow2 ? 3 : 1);
    }
    used_textures = r.asset.textures.size();

    const auto tris = aicha::cabin::collision_triangles(flat);
    aicha::cabin::CollisionWorld cw;
    const auto c0 = std::chrono::steady_clock::now();
    cw.build(tris, 8.0f);
    const double collision_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c0).count();

    std::printf("GLB file bytes:           %zu\n", bytes.size());
    std::printf("GLB parse (host):         %.1f ms\n", parse_ms);
    std::printf("nodes:                    %zu\n", r.asset.nodes.size());
    std::printf("meshes:                   %zu\n", r.asset.meshes.size());
    std::printf("draw items (instances):   %zu (blended %zu, textured %zu)\n", flat.size(), blended, textured_draws);
    std::printf("unique mesh primitives:   %zu\n", unique.size());
    std::printf("unique vertices:          %zu\n", unique_verts);
    std::printf("unique triangles:         %zu\n", unique_tris);
    std::printf("triangles drawn (all):    %zu\n", draw_tris);
    std::printf("materials:                %zu\n", r.asset.materials.size());
    std::printf("textures / images:        %zu / %zu\n", used_textures, r.asset.images.size());
    std::printf("texture RGBA bytes (CPU): %zu (%.2f MB)\n", tex_pixels_bytes, tex_pixels_bytes / 1048576.0);
    std::printf("texture GPU bytes est.:   %zu (%.2f MB, with mipmaps)\n", tex_mip_bytes, tex_mip_bytes / 1048576.0);
    std::printf("vertex+index GPU bytes:   %zu (%.2f MB, 32 B/vertex, 2 B/index)\n",
                unique_verts * 32 + unique_tris * 3 * 2, (unique_verts * 32 + unique_tris * 3 * 2) / 1048576.0);
    std::printf("collision triangles:      %zu (walkable %zu, walls %zu)\n", cw.triangle_count(), cw.walkable_count(), cw.wall_count());
    std::printf("collision build (host):   %.1f ms, grid entries %zu\n", collision_ms, cw.grid_entries());
    std::printf("collision CPU bytes est.: %.2f MB\n", (cw.triangle_count() * 64 + cw.grid_entries() * 4) / 1048576.0);
    return 0;
}
