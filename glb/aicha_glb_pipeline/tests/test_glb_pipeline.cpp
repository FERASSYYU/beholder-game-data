#include "aicha/glb/glb_gles2_bridge.hpp"
#include "aicha/glb/glb_loader.hpp"
#include "aicha/glb/glb_vfs.hpp"

#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

bool approx_eq(float a, float b, float eps = 1e-5f) {
    return std::fabs(a - b) <= eps;
}

void append_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void append_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void append_f32(std::vector<uint8_t>& out, float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    append_u32(out, u);
}

void pad_to_4(std::vector<uint8_t>& buf, uint8_t pad_byte = 0x00u) {
    while (buf.size() % 4u != 0u) {
        buf.push_back(pad_byte);
    }
}

std::vector<uint8_t> pack_glb(const std::string& json, const std::vector<uint8_t>& bin) {
    std::vector<uint8_t> json_bytes(json.begin(), json.end());
    pad_to_4(json_bytes, 0x20u);

    std::vector<uint8_t> bin_padded = bin;
    pad_to_4(bin_padded, 0x00u);

    const uint32_t total_len =
        12u +
        8u + static_cast<uint32_t>(json_bytes.size()) +
        8u + static_cast<uint32_t>(bin_padded.size());

    std::vector<uint8_t> glb;
    glb.reserve(total_len);
    append_u32(glb, 0x46546C67u);
    append_u32(glb, 2u);
    append_u32(glb, total_len);

    append_u32(glb, static_cast<uint32_t>(json_bytes.size()));
    append_u32(glb, 0x4E4F534Au);
    glb.insert(glb.end(), json_bytes.begin(), json_bytes.end());

    append_u32(glb, static_cast<uint32_t>(bin_padded.size()));
    append_u32(glb, 0x004E4942u);
    glb.insert(glb.end(), bin_padded.begin(), bin_padded.end());
    return glb;
}

std::vector<uint8_t> make_1x1_red_png() {
    return {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4,
        0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41,
        0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0,
        0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99,
        0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
        0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82
    };
}

class MemoryTestVfs final : public aicha::glb::IVfsSource {
public:
    void put(const std::string& path, std::vector<uint8_t> data) {
        files_[path] = std::move(data);
    }

    aicha::glb::ModelLoadError read_file(
        const std::string& path,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const override {
        if (path.find("..") != std::string::npos || (!path.empty() && path.front() == '/')) {
            return {aicha::glb::LoadErrorCode::PathTraversalDenied, aicha::glb::LoadStage::FileRead, "Blocked path", {}};
        }
        auto it = files_.find(path);
        if (it == files_.end()) {
            return {aicha::glb::LoadErrorCode::FileNotFound, aicha::glb::LoadStage::FileRead, "Not found: " + path, {}};
        }
        if (it->second.size() > max_bytes) {
            return {aicha::glb::LoadErrorCode::FileTooLarge, aicha::glb::LoadStage::FileRead, "Too large", {}};
        }
        out_bytes = it->second;
        return {};
    }

    aicha::glb::ModelLoadError resolve_relative(
        const std::string& base_asset_path,
        const std::string& uri,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const override {
        if (uri.find("..") != std::string::npos || (!uri.empty() && uri.front() == '/')) {
            return {aicha::glb::LoadErrorCode::PathTraversalDenied, aicha::glb::LoadStage::FileRead, "URI traversal blocked: " + uri, {}};
        }
        std::string dir;
        const auto slash = base_asset_path.find_last_of('/');
        if (slash != std::string::npos) {
            dir = base_asset_path.substr(0, slash + 1);
        }
        return read_file(dir + uri, max_bytes, out_bytes);
    }

private:
    std::map<std::string, std::vector<uint8_t>> files_;
};

std::vector<uint8_t> make_minimal_triangle_glb() {
    std::vector<uint8_t> bin;
    append_u16(bin, 0);
    append_u16(bin, 1);
    append_u16(bin, 2);
    append_u16(bin, 0);

    append_f32(bin, 0.0f); append_f32(bin, 0.0f); append_f32(bin, 0.0f);
    append_f32(bin, 1.0f); append_f32(bin, 0.0f); append_f32(bin, 0.0f);
    append_f32(bin, 0.0f); append_f32(bin, 1.0f); append_f32(bin, 0.0f);

    const std::string json = R"({
      "asset": {"version": "2.0", "generator": "AichaFixture"},
      "buffers": [{"byteLength": 44}],
      "bufferViews": [
        {"buffer": 0, "byteOffset": 0, "byteLength": 6, "target": 34963},
        {"buffer": 0, "byteOffset": 8, "byteLength": 36, "target": 34962}
      ],
      "accessors": [
        {"bufferView": 0, "componentType": 5123, "count": 3, "type": "SCALAR"},
        {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0]}
      ],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 1}, "indices": 0}]}],
      "nodes": [{"mesh": 0, "translation": [0, 2, 0]}],
      "scenes": [{"nodes": [0]}],
      "scene": 0
    })";
    return pack_glb(json, bin);
}

void test_minimal_glb() {
    aicha::glb::GlbAssetLoader loader;
    const auto glb = make_minimal_triangle_glb();
    const auto res = loader.load_from_memory(glb.data(), glb.size(), "triangle.glb");
    assert(res.ok());
    assert(res.asset.meshes.size() == 1);
    assert(res.asset.meshes[0].primitives[0].vertices.size() == 3);
    assert(!res.asset.meshes[0].primitives[0].vertices[0].has_normal);
    assert(approx_eq(res.asset.nodes[0].world_matrix[3][1], 2.0f));
}

void test_sparse_accessor() {
    std::vector<uint8_t> bin;
    for (int i = 0; i < 9; ++i) {
        append_f32(bin, 0.0f);
    }
    append_u16(bin, 1u);
    append_u16(bin, 0u);
    append_f32(bin, 5.0f);
    append_f32(bin, 6.0f);
    append_f32(bin, 7.0f);

    const std::string json = R"({
      "asset": {"version": "2.0"},
      "buffers": [{"byteLength": 52}],
      "bufferViews": [
        {"buffer": 0, "byteOffset": 0, "byteLength": 36},
        {"buffer": 0, "byteOffset": 36, "byteLength": 2},
        {"buffer": 0, "byteOffset": 40, "byteLength": 12}
      ],
      "accessors": [
        {
          "bufferView": 0,
          "componentType": 5126,
          "count": 3,
          "type": "VEC3",
          "min": [0, 0, 0],
          "max": [5, 6, 7],
          "sparse": {
            "count": 1,
            "indices": {"bufferView": 1, "componentType": 5123},
            "values": {"bufferView": 2}
          }
        }
      ],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "mode": 4}]}],
      "nodes": [{"mesh": 0}],
      "scenes": [{"nodes": [0]}],
      "scene": 0
    })";

    const auto glb = pack_glb(json, bin);
    aicha::glb::GlbAssetLoader loader;
    const auto res = loader.load_from_memory(glb.data(), glb.size(), "sparse.glb");
    assert(res.ok());
    assert(res.asset.metadata.has_sparse_accessors);
    const auto& verts = res.asset.meshes[0].primitives[0].vertices;
    assert(verts.size() == 3);
    assert(approx_eq(verts[0].position.x, 0.0f));
    assert(approx_eq(verts[1].position.x, 5.0f));
    assert(approx_eq(verts[1].position.y, 6.0f));
    assert(approx_eq(verts[1].position.z, 7.0f));
    assert(approx_eq(verts[2].position.z, 0.0f));
}

void test_external_uris_and_sandbox() {
    std::vector<uint8_t> ext_bin;
    append_f32(ext_bin, 0.0f); append_f32(ext_bin, 0.0f); append_f32(ext_bin, 0.0f);
    append_f32(ext_bin, 1.0f); append_f32(ext_bin, 0.0f); append_f32(ext_bin, 0.0f);
    append_f32(ext_bin, 0.0f); append_f32(ext_bin, 1.0f); append_f32(ext_bin, 0.0f);

    const std::string valid_gltf = R"({
      "asset": {"version": "2.0"},
      "buffers": [{"uri": "mesh.bin", "byteLength": 36}],
      "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}],
      "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0]}],
      "images": [{"uri": "albedo.png"}],
      "textures": [{"source": 0}],
      "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
      "nodes": [{"mesh": 0}],
      "scenes": [{"nodes": [0]}],
      "scene": 0
    })";

    MemoryTestVfs vfs;
    vfs.put("models/prop.gltf", std::vector<uint8_t>(valid_gltf.begin(), valid_gltf.end()));
    vfs.put("models/mesh.bin", ext_bin);
    vfs.put("models/albedo.png", make_1x1_red_png());

    aicha::glb::GlbAssetLoader loader;
    const auto res = loader.load_from_vfs(vfs, "models/prop.gltf");
    assert(res.ok());
    assert(res.asset.images.size() == 1);
    assert(res.asset.images[0].decoded);
    assert(res.asset.images[0].width == 1 && res.asset.images[0].height == 1);
    assert(res.asset.materials[0].base_color_texture == 0);

    const std::string malicious_gltf = R"({
      "asset": {"version": "2.0"},
      "buffers": [{"uri": "../secret.bin", "byteLength": 36}],
      "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}],
      "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}],
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
      "nodes": [{"mesh": 0}],
      "scenes": [{"nodes": [0]}],
      "scene": 0
    })";
    vfs.put("models/evil.gltf", std::vector<uint8_t>(malicious_gltf.begin(), malicious_gltf.end()));
    const auto evil_res = loader.load_from_vfs(vfs, "models/evil.gltf");
    assert(!evil_res.ok());
    assert(evil_res.error.code == aicha::glb::LoadErrorCode::PathTraversalDenied);
}

void test_multi_material_and_hierarchy() {
    std::vector<uint8_t> bin;
    append_f32(bin, 0.0f); append_f32(bin, 0.0f); append_f32(bin, 0.0f);
    append_f32(bin, 1.0f); append_f32(bin, 0.0f); append_f32(bin, 0.0f);
    append_f32(bin, 0.0f); append_f32(bin, 1.0f); append_f32(bin, 0.0f);

    append_f32(bin, 0.0f); append_f32(bin, 0.0f); append_f32(bin, 1.0f);
    append_f32(bin, 2.0f); append_f32(bin, 0.0f); append_f32(bin, 1.0f);
    append_f32(bin, 0.0f); append_f32(bin, 2.0f); append_f32(bin, 1.0f);

    const std::string json = R"({
      "asset": {"version": "2.0"},
      "buffers": [{"byteLength": 72}],
      "bufferViews": [
        {"buffer": 0, "byteOffset": 0, "byteLength": 36},
        {"buffer": 0, "byteOffset": 36, "byteLength": 36}
      ],
      "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0]},
        {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,1], "max": [2,2,1]}
      ],
      "materials": [
        {"name": "OpaqueBody", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.2, 0.2, 1.0], "metallicFactor": 0.1, "roughnessFactor": 0.9}},
        {"name": "AlphaVisor", "alphaMode": "MASK", "alphaCutoff": 0.4, "doubleSided": true, "pbrMetallicRoughness": {"baseColorFactor": [0.1, 0.9, 0.9, 1.0]}}
      ],
      "meshes": [
        {
          "name": "MultiMatMesh",
          "primitives": [
            {"attributes": {"POSITION": 0}, "material": 0},
            {"attributes": {"POSITION": 1}, "material": 1}
          ]
        }
      ],
      "nodes": [
        {"name": "Parent", "translation": [10, 0, 0], "children": [1]},
        {"name": "Child", "translation": [0, 5, 0], "mesh": 0}
      ],
      "scenes": [{"nodes": [0]}],
      "scene": 0
    })";

    const auto glb = pack_glb(json, bin);
    aicha::glb::GlbAssetLoader loader;
    const auto res = loader.load_from_memory(glb.data(), glb.size(), "multimat.glb");
    assert(res.ok());
    assert(res.asset.materials.size() == 2);
    assert(res.asset.materials[0].alpha_mode == aicha::glb::AlphaMode::Opaque);
    assert(res.asset.materials[1].alpha_mode == aicha::glb::AlphaMode::Mask);
    assert(res.asset.materials[1].double_sided);
    assert(approx_eq(res.asset.materials[1].alpha_cutoff, 0.4f));

    assert(res.asset.meshes[0].primitives.size() == 2);
    assert(res.asset.meshes[0].primitives[0].material_index == 0);
    assert(res.asset.meshes[0].primitives[1].material_index == 1);

    assert(approx_eq(res.asset.nodes[1].world_matrix[3][0], 10.0f));
    assert(approx_eq(res.asset.nodes[1].world_matrix[3][1], 5.0f));
    assert(res.asset.bounds.valid);
    assert(approx_eq(res.asset.bounds.min.x, 10.0f));
    assert(approx_eq(res.asset.bounds.max.x, 12.0f));
}

void test_unsupported_required_extension() {
    const std::string json = R"({
      "asset": {"version": "2.0"},
      "extensionsUsed": ["KHR_draco_mesh_compression"],
      "extensionsRequired": ["KHR_draco_mesh_compression"]
    })";
    const auto glb = pack_glb(json, {});
    aicha::glb::GlbAssetLoader loader;
    const auto res = loader.load_from_memory(glb.data(), glb.size(), "draco.glb");
    assert(!res.ok());
    assert(res.error.code == aicha::glb::LoadErrorCode::UnsupportedRequiredExtension);
    assert(res.error.extension_name == "KHR_draco_mesh_compression");
}

void test_truncated_and_corrupt() {
    aicha::glb::GlbAssetLoader loader;
    const auto glb = make_minimal_triangle_glb();
    const auto trunc = loader.load_from_memory(glb.data(), 10u, "trunc.glb");
    assert(!trunc.ok());
    assert(trunc.error.code == aicha::glb::LoadErrorCode::TruncatedData);

    std::vector<uint8_t> bad_magic = glb;
    bad_magic[0] = 'X';
    const auto bad = loader.load_from_memory(bad_magic.data(), bad_magic.size(), "bad.glb");
    assert(!bad.ok());
}

void test_limits_and_gles2_plan() {
    aicha::glb::ModelLimits limits;
    limits.max_file_bytes = 16u;
    aicha::glb::GlbAssetLoader limited_loader(limits);
    const auto glb = make_minimal_triangle_glb();
    const auto too_big = limited_loader.load_from_memory(glb.data(), glb.size(), "big.glb");
    assert(!too_big.ok());
    assert(too_big.error.code == aicha::glb::LoadErrorCode::FileTooLarge);

    aicha::glb::ModelAsset asset;
    asset.meshes.resize(1);
    asset.meshes[0].primitives.resize(1);
    asset.meshes[0].primitives[0].has_32bit_indices = true;
    asset.meshes[0].primitives[0].indices_u32.resize(6);

    const aicha::glb::Gles2Capabilities caps{2048, false, false};
    const auto plan = aicha::glb::build_gles2_upload_plan(asset, caps);
    assert(!plan.compatible_without_splitting);
    assert(plan.primitives[0].needs_index_split_or_16bit_fallback);
}

} // namespace

int main() {
    test_minimal_glb();
    test_sparse_accessor();
    test_external_uris_and_sandbox();
    test_multi_material_and_hierarchy();
    test_unsupported_required_extension();
    test_truncated_and_corrupt();
    test_limits_and_gles2_plan();
    std::cout << "All AICHA GLB pipeline unit tests passed.\n";
    return 0;
}
