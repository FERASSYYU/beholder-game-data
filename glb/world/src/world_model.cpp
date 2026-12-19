#include "world_model.hpp"

#include <algorithm>
#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace aicha::world {

namespace {

constexpr int kMaxDepth = 64;  // guards against malformed node graphs

void visit(const aicha::glb::ModelAsset& asset, int32_t node_index, const glm::mat4& parent,
           int depth, std::vector<FlatPrimitive>& out) {
    if (depth > kMaxDepth) return;
    if (node_index < 0 || static_cast<size_t>(node_index) >= asset.nodes.size()) return;
    const aicha::glb::ModelNode& node = asset.nodes[static_cast<size_t>(node_index)];
    const glm::mat4 local = node.has_matrix
        ? node.local_matrix
        : glm::translate(glm::mat4(1.0f), node.translation) * glm::mat4_cast(node.rotation) *
              glm::scale(glm::mat4(1.0f), node.scale);
    const glm::mat4 world = parent * local;

    if (node.mesh_index >= 0 && static_cast<size_t>(node.mesh_index) < asset.meshes.size()) {
        for (const aicha::glb::MeshPrimitive& prim : asset.meshes[static_cast<size_t>(node.mesh_index)].primitives) {
            FlatPrimitive fp;
            fp.prim = &prim;
            fp.local = world;
            if (prim.material_index >= 0 && static_cast<size_t>(prim.material_index) < asset.materials.size()) {
                const aicha::glb::Material& mat = asset.materials[static_cast<size_t>(prim.material_index)];
                fp.color[0] = mat.base_color_factor.r;
                fp.color[1] = mat.base_color_factor.g;
                fp.color[2] = mat.base_color_factor.b;
                fp.color[3] = mat.base_color_factor.a;
                fp.has_base_texture = mat.base_color_texture >= 0;
                fp.base_texture = mat.base_color_texture;
                fp.base_texcoord = mat.base_color_texcoord;
                fp.alpha_mode = static_cast<int>(mat.alpha_mode);
                fp.alpha_cutoff = mat.alpha_cutoff;
                fp.double_sided = mat.double_sided;
            }
            out.push_back(fp);
        }
    }
    for (int32_t child : node.children) visit(asset, child, world, depth + 1, out);
}

} // namespace

std::vector<FlatPrimitive> flatten_model(const aicha::glb::ModelAsset& asset) {
    std::vector<FlatPrimitive> out;
    const glm::mat4 identity(1.0f);
    if (!asset.scenes.empty()) {
        const size_t si = static_cast<size_t>(
            std::max(0, std::min(asset.default_scene, static_cast<int32_t>(asset.scenes.size()) - 1)));
        for (int32_t root : asset.scenes[si].root_nodes) visit(asset, root, identity, 0, out);
    }
    if (out.empty()) {
        // No usable scene graph: take every mesh as-is.
        for (const aicha::glb::ModelMesh& mesh : asset.meshes) {
            for (const aicha::glb::MeshPrimitive& prim : mesh.primitives) {
                FlatPrimitive fp;
                fp.prim = &prim;
                out.push_back(fp);
            }
        }
    }
    return out;
}

ModelBox compute_model_box(const aicha::glb::ModelAsset& asset) {
    const float inf = std::numeric_limits<float>::max();
    glm::vec3 mn(inf), mx(-inf);
    for (const FlatPrimitive& fp : flatten_model(asset)) {
        for (const aicha::glb::Vertex& v : fp.prim->vertices) {
            const glm::vec3 p = glm::vec3(fp.local * glm::vec4(v.position, 1.0f));
            mn = glm::min(mn, p);
            mx = glm::max(mx, p);
        }
    }
    if (!(mn.x <= mx.x)) return ModelBox{glm::vec3(-1.0f), glm::vec3(1.0f)};
    return ModelBox{mn, mx};
}

} // namespace aicha::world
