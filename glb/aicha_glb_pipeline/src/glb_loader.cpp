#define CGLTF_IMPLEMENTATION
#include "cgltf/cgltf.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

#include "aicha/glb/glb_loader.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string_view>

namespace {

// glTF URIs are RFC 3986 percent-encoded (e.g. "my%20file.bin"). Decode before
// handing them to the sandboxed VFS; the VFS still rejects traversal afterwards.
std::string percent_decode(const char* in) {
    std::string out;
    if (!in) return out;
    for (const char* p = in; *p; ++p) {
        if (*p == '%' && p[1] && p[2] && std::isxdigit(static_cast<unsigned char>(p[1])) &&
            std::isxdigit(static_cast<unsigned char>(p[2]))) {
            const std::string hex(p + 1, 2);
            out.push_back(static_cast<char>(std::strtol(hex.c_str(), nullptr, 16)));
            p += 2;
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

} // namespace

namespace aicha::glb {

namespace {

bool is_known_unsupported_extension(std::string_view ext) {
    return ext == "KHR_draco_mesh_compression" ||
           ext == "EXT_meshopt_compression" ||
           ext == "KHR_texture_basisu" ||
           ext == "KHR_texture_transform" ||
           ext == "KHR_materials_unlit";
}

PrimitiveTopology map_topology(cgltf_primitive_type type) {
    switch (type) {
        case cgltf_primitive_type_points: return PrimitiveTopology::Points;
        case cgltf_primitive_type_lines: return PrimitiveTopology::Lines;
        case cgltf_primitive_type_line_loop: return PrimitiveTopology::LineLoop;
        case cgltf_primitive_type_line_strip: return PrimitiveTopology::LineStrip;
        case cgltf_primitive_type_triangles: return PrimitiveTopology::Triangles;
        case cgltf_primitive_type_triangle_strip: return PrimitiveTopology::TriangleStrip;
        case cgltf_primitive_type_triangle_fan: return PrimitiveTopology::TriangleFan;
        default: return PrimitiveTopology::Triangles;
    }
}

AlphaMode map_alpha_mode(cgltf_alpha_mode mode) {
    switch (mode) {
        case cgltf_alpha_mode_opaque: return AlphaMode::Opaque;
        case cgltf_alpha_mode_mask: return AlphaMode::Mask;
        case cgltf_alpha_mode_blend: return AlphaMode::Blend;
        default: return AlphaMode::Opaque;
    }
}

TextureWrapMode map_wrap(cgltf_int wrap) {
    switch (wrap) {
        case 33071: return TextureWrapMode::ClampToEdge;
        case 33648: return TextureWrapMode::MirroredRepeat;
        case 10497:
        default: return TextureWrapMode::Repeat;
    }
}

TextureFilterMode map_filter(cgltf_int filter, TextureFilterMode fallback) {
    switch (filter) {
        case 9728: return TextureFilterMode::Nearest;
        case 9729: return TextureFilterMode::Linear;
        case 9984: return TextureFilterMode::NearestMipmapNearest;
        case 9985: return TextureFilterMode::LinearMipmapNearest;
        case 9986: return TextureFilterMode::NearestMipmapLinear;
        case 9987: return TextureFilterMode::LinearMipmapLinear;
        default: return fallback;
    }
}

bool is_finite_vec3(const glm::vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool check_glb_header_if_present(const uint8_t* data, size_t size, ModelLoadError& err) {
    if (size < 4) {
        err = {LoadErrorCode::TruncatedData, LoadStage::GlbParse, "Buffer too small for header", {}};
        return false;
    }
    uint32_t magic = 0;
    std::memcpy(&magic, data, sizeof(magic));
    const uint32_t glb_magic = 0x46546C67u;
    if (magic == glb_magic) {
        if (size < 12) {
            err = {LoadErrorCode::TruncatedData, LoadStage::GlbParse, "Truncated GLB header", {}};
            return false;
        }
        uint32_t version = 0;
        uint32_t length = 0;
        std::memcpy(&version, data + 4, sizeof(version));
        std::memcpy(&length, data + 8, sizeof(length));
        if (version != 2u) {
            err = {LoadErrorCode::InvalidHeader, LoadStage::GlbParse, "Only GLB version 2 is supported", {}};
            return false;
        }
        if (length > size) {
            err = {LoadErrorCode::TruncatedData, LoadStage::GlbParse, "GLB declared length exceeds available buffer", {}};
            return false;
        }
    }
    return true;
}

bool decode_image_bytes(
    const uint8_t* bytes,
    size_t byte_len,
    const ModelLimits& limits,
    ImageAsset& out_img,
    ModelLoadError& err) {
    if (bytes == nullptr || byte_len == 0) {
        err = {LoadErrorCode::MissingResource, LoadStage::MaterialsAndTextures, "Empty image buffer", {}};
        return false;
    }

    const int capped_len = static_cast<int>(
        std::min<size_t>(byte_len, static_cast<size_t>(std::numeric_limits<int>::max())));

    int w = 0;
    int h = 0;
    int comp = 0;
    if (!stbi_info_from_memory(bytes, capped_len, &w, &h, &comp)) {
        err = {LoadErrorCode::ImageDecodeFailed, LoadStage::MaterialsAndTextures, "stbi_info_from_memory failed", {}};
        return false;
    }

    if (w <= 0 || h <= 0 ||
        static_cast<uint32_t>(w) > limits.max_image_width ||
        static_cast<uint32_t>(h) > limits.max_image_height) {
        err = {LoadErrorCode::ImageTooLarge, LoadStage::MaterialsAndTextures, "Image dimensions exceed configured limits", {}};
        return false;
    }

    const size_t expected_rgba_bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    if (expected_rgba_bytes > limits.max_decoded_image_bytes) {
        err = {LoadErrorCode::ImageTooLarge, LoadStage::MaterialsAndTextures, "Decoded RGBA size exceeds max_decoded_image_bytes", {}};
        return false;
    }

    stbi_uc* pixels = stbi_load_from_memory(bytes, capped_len, &w, &h, &comp, 4);
    if (pixels == nullptr) {
        err = {LoadErrorCode::ImageDecodeFailed, LoadStage::MaterialsAndTextures, "stbi_load_from_memory failed", {}};
        return false;
    }

    out_img.width = w;
    out_img.height = h;
    out_img.channels = 4;
    out_img.decoded = true;
    out_img.rgba_pixels.assign(pixels, pixels + expected_rgba_bytes);
    stbi_image_free(pixels);
    return true;
}

bool read_accessor_vec3(const cgltf_accessor* acc, size_t index, glm::vec3& out) {
    if (!acc || index >= acc->count) {
        return false;
    }
    float v[3]{0.0f, 0.0f, 0.0f};
    if (!cgltf_accessor_read_float(acc, index, v, 3)) {
        return false;
    }
    out = glm::vec3(v[0], v[1], v[2]);
    return true;
}

bool read_accessor_vec2(const cgltf_accessor* acc, size_t index, glm::vec2& out) {
    if (!acc || index >= acc->count) {
        return false;
    }
    float v[2]{0.0f, 0.0f};
    if (!cgltf_accessor_read_float(acc, index, v, 2)) {
        return false;
    }
    out = glm::vec2(v[0], v[1]);
    return true;
}

bool read_accessor_vec4(const cgltf_accessor* acc, size_t index, glm::vec4& out) {
    if (!acc || index >= acc->count) {
        return false;
    }
    float v[4]{0.0f, 0.0f, 0.0f, 1.0f};
    if (!cgltf_accessor_read_float(acc, index, v, 4)) {
        return false;
    }
    out = glm::vec4(v[0], v[1], v[2], v[3]);
    return true;
}

template <typename T>
int32_t safe_ptr_index(const T* ptr, const T* base, size_t count) {
    if (ptr == nullptr || base == nullptr || count == 0 || ptr < base) {
        return -1;
    }
    const auto idx = static_cast<size_t>(ptr - base);
    if (idx >= count) {
        return -1;
    }
    return static_cast<int32_t>(idx);
}

} // namespace

void ModelAsset::clear() noexcept {
    metadata = {};
    bounds = {};
    default_scene = 0;
    scenes.clear();
    nodes.clear();
    meshes.clear();
    materials.clear();
    textures.clear();
    images.clear();
    samplers.clear();
    skins.clear();
    animations.clear();
}

GlbAssetLoader::GlbAssetLoader(ModelLimits limits)
    : limits_(limits) {}

ModelLoadResult GlbAssetLoader::load_from_memory(
    const uint8_t* data,
    size_t size,
    const std::string& source_name,
    const IVfsSource* vfs,
    const std::string& base_asset_path) const {
    ModelLoadResult result;
    result.asset.metadata.source_name = source_name;
    result.asset.metadata.source_bytes = size;

    if (data == nullptr || size == 0) {
        result.error = {LoadErrorCode::InvalidArguments, LoadStage::InputValidation, "Input buffer is null or empty", {}};
        return result;
    }
    if (size > limits_.max_file_bytes) {
        result.error = {LoadErrorCode::FileTooLarge, LoadStage::InputValidation, "Input buffer exceeds max_file_bytes", {}};
        return result;
    }
    if (!check_glb_header_if_present(data, size, result.error)) {
        return result;
    }

    cgltf_options options{};
    cgltf_data* cdata = nullptr;
    const cgltf_result parse_res = cgltf_parse(&options, data, size, &cdata);

    struct CgltfGuard {
        cgltf_data* ptr;
        ~CgltfGuard() {
            if (ptr) {
                cgltf_free(ptr);
            }
        }
    } guard{cdata};

    if (parse_res != cgltf_result_success || cdata == nullptr) {
        result.error = {LoadErrorCode::InvalidChunk, LoadStage::GlbParse, "cgltf_parse failed", {}};
        return result;
    }

    // GLB: cgltf_parse leaves the embedded BIN chunk unmapped until buffers are loaded.
    if (cdata->file_type == cgltf_file_type_glb) {
        const cgltf_result buf_res = cgltf_load_buffers(&options, cdata, nullptr);
        if (buf_res != cgltf_result_success) {
            result.error = {LoadErrorCode::InvalidChunk, LoadStage::BuffersAndAccessors, "cgltf_load_buffers failed for GLB BIN chunk", {}};
            return result;
        }
    }

    // 1. Extensions Audit (before external buffer fetch / strict validate so unsupported extensions report cleanly)
    if (cdata->asset.generator) {
        result.asset.metadata.generator = cdata->asset.generator;
    }
    if (cdata->asset.version) {
        result.asset.metadata.version = cdata->asset.version;
    }
    for (cgltf_size i = 0; i < cdata->extensions_used_count; ++i) {
        if (cdata->extensions_used[i]) {
            result.asset.metadata.extensions_used.emplace_back(cdata->extensions_used[i]);
        }
    }
    for (cgltf_size i = 0; i < cdata->extensions_required_count; ++i) {
        const char* ext = cdata->extensions_required[i];
        if (!ext) {
            continue;
        }
        result.asset.metadata.extensions_required.emplace_back(ext);
        if (is_known_unsupported_extension(ext)) {
            result.asset.metadata.unsupported_required_extensions.emplace_back(ext);
            result.error = {
                LoadErrorCode::UnsupportedRequiredExtension,
                LoadStage::ExtensionsAudit,
                "Required extension is not supported by AICHA GLB Asset Pipeline 0.1",
                ext
            };
            return result;
        }
    }
    for (const auto& ext : result.asset.metadata.extensions_used) {
        if (is_known_unsupported_extension(ext)) {
            result.asset.metadata.warnings.push_back(
                std::string("Optional extension not decoded in 0.1 (ignored safely): ") + ext);
        }
    }

    if (cdata->file_type == cgltf_file_type_gltf && limits_.allow_external_uris) {
        if (vfs == nullptr) {
            result.error = {LoadErrorCode::MissingResource, LoadStage::BuffersAndAccessors, "External glTF requires IVfsSource", {}};
            return result;
        }
        for (cgltf_size i = 0; i < cdata->buffers_count; ++i) {
            cgltf_buffer& buf = cdata->buffers[i];
            if (buf.data == nullptr && buf.uri != nullptr && buf.uri[0] != '\0') {
                std::vector<uint8_t> buf_bytes;
                const ModelLoadError vfs_err = vfs->resolve_relative(base_asset_path, percent_decode(buf.uri), limits_.max_file_bytes, buf_bytes);
                if (!vfs_err.ok()) {
                    result.error = vfs_err;
                    return result;
                }
                if (buf_bytes.size() < buf.size) {
                    result.error = {LoadErrorCode::TruncatedData, LoadStage::BuffersAndAccessors, "External buffer smaller than declared size", {}};
                    return result;
                }
                auto* owned = static_cast<uint8_t*>(std::malloc(buf_bytes.size()));
                if (!owned) {
                    result.error = {LoadErrorCode::InternalError, LoadStage::BuffersAndAccessors, "Buffer allocation failed", {}};
                    return result;
                }
                std::memcpy(owned, buf_bytes.data(), buf_bytes.size());
                buf.data = owned;
                buf.data_free_method = cgltf_data_free_method_memory_free;
            }
        }
    }

    if (limits_.strict_validation) {
        const cgltf_result val_res = cgltf_validate(cdata);
        if (val_res != cgltf_result_success) {
            result.error = {LoadErrorCode::ValidationFailed, LoadStage::Validation, "cgltf_validate failed", {}};
            return result;
        }
    }

    // 2. Resource Limits Check
    if (cdata->meshes_count > limits_.max_meshes ||
        cdata->nodes_count > limits_.max_nodes ||
        cdata->materials_count > limits_.max_materials ||
        cdata->textures_count > limits_.max_textures ||
        cdata->images_count > limits_.max_images ||
        cdata->skins_count > limits_.max_skins ||
        cdata->animations_count > limits_.max_animations) {
        result.error = {LoadErrorCode::ResourceLimitExceeded, LoadStage::Validation, "Asset counts exceed ModelLimits", {}};
        return result;
    }

    for (cgltf_size i = 0; i < cdata->accessors_count; ++i) {
        if (cdata->accessors[i].is_sparse) {
            result.asset.metadata.has_sparse_accessors = true;
            break;
        }
    }

    // 3. Samplers
    result.asset.samplers.reserve(cdata->samplers_count);
    for (cgltf_size i = 0; i < cdata->samplers_count; ++i) {
        const cgltf_sampler& s = cdata->samplers[i];
        Sampler out_s;
        out_s.min_filter = map_filter(s.min_filter, TextureFilterMode::LinearMipmapLinear);
        out_s.mag_filter = map_filter(s.mag_filter, TextureFilterMode::Linear);
        out_s.wrap_s = map_wrap(s.wrap_s);
        out_s.wrap_t = map_wrap(s.wrap_t);
        result.asset.samplers.push_back(out_s);
    }

    // 4. Images
    result.asset.images.reserve(cdata->images_count);
    for (cgltf_size i = 0; i < cdata->images_count; ++i) {
        const cgltf_image& img = cdata->images[i];
        ImageAsset out_img;
        if (img.name) {
            out_img.name = img.name;
        }
        if (img.uri) {
            out_img.uri = img.uri;
        }

        if (img.buffer_view != nullptr && img.buffer_view->buffer != nullptr && img.buffer_view->buffer->data != nullptr) {
            out_img.is_embedded = true;
            const auto* base = static_cast<const uint8_t*>(img.buffer_view->buffer->data);
            const size_t offset = img.buffer_view->offset;
            const size_t len = img.buffer_view->size;
            if (offset > img.buffer_view->buffer->size || len > img.buffer_view->buffer->size - offset) {
                result.error = {LoadErrorCode::BufferOutOfBounds, LoadStage::MaterialsAndTextures, "Image buffer_view out of bounds", {}};
                return result;
            }
            if (!decode_image_bytes(base + offset, len, limits_, out_img, result.error)) {
                return result;
            }
        } else if (img.uri != nullptr && img.uri[0] != '\0') {
            if (!limits_.allow_external_uris || vfs == nullptr) {
                result.asset.metadata.warnings.push_back(
                    std::string("External image URI skipped (no VFS or disallowed): ") + img.uri);
            } else {
                std::vector<uint8_t> img_bytes;
                const ModelLoadError vfs_err = vfs->resolve_relative(base_asset_path, percent_decode(img.uri), limits_.max_file_bytes, img_bytes);
                if (!vfs_err.ok()) {
                    result.error = vfs_err;
                    return result;
                }
                if (!decode_image_bytes(img_bytes.data(), img_bytes.size(), limits_, out_img, result.error)) {
                    return result;
                }
            }
        }
        result.asset.images.push_back(std::move(out_img));
    }

    // 5. Textures
    result.asset.textures.reserve(cdata->textures_count);
    for (cgltf_size i = 0; i < cdata->textures_count; ++i) {
        const cgltf_texture& tex = cdata->textures[i];
        Texture out_tex;
        if (tex.name) {
            out_tex.name = tex.name;
        }
        out_tex.image_index = safe_ptr_index(tex.image, cdata->images, cdata->images_count);
        out_tex.sampler_index = safe_ptr_index(tex.sampler, cdata->samplers, cdata->samplers_count);
        result.asset.textures.push_back(std::move(out_tex));
    }

    // 6. Materials
    result.asset.materials.reserve(cdata->materials_count);
    for (cgltf_size i = 0; i < cdata->materials_count; ++i) {
        const cgltf_material& mat = cdata->materials[i];
        Material out_mat;
        if (mat.name) {
            out_mat.name = mat.name;
        }
        out_mat.alpha_mode = map_alpha_mode(mat.alpha_mode);
        out_mat.alpha_cutoff = mat.alpha_cutoff;
        out_mat.double_sided = mat.double_sided != 0;
        out_mat.unlit_hint = mat.unlit != 0;

        if (mat.has_pbr_metallic_roughness) {
            const auto& pbr = mat.pbr_metallic_roughness;
            out_mat.base_color_factor = glm::vec4(
                pbr.base_color_factor[0], pbr.base_color_factor[1],
                pbr.base_color_factor[2], pbr.base_color_factor[3]);
            out_mat.metallic_factor = pbr.metallic_factor;
            out_mat.roughness_factor = pbr.roughness_factor;

            out_mat.base_color_texture = safe_ptr_index(pbr.base_color_texture.texture, cdata->textures, cdata->textures_count);
            out_mat.base_color_texcoord = static_cast<uint32_t>(pbr.base_color_texture.texcoord);

            out_mat.metallic_roughness_texture = safe_ptr_index(pbr.metallic_roughness_texture.texture, cdata->textures, cdata->textures_count);
            out_mat.metallic_roughness_texcoord = static_cast<uint32_t>(pbr.metallic_roughness_texture.texcoord);
        }
        out_mat.normal_texture = safe_ptr_index(mat.normal_texture.texture, cdata->textures, cdata->textures_count);
        out_mat.normal_scale = mat.normal_texture.scale;
        out_mat.occlusion_texture = safe_ptr_index(mat.occlusion_texture.texture, cdata->textures, cdata->textures_count);
        out_mat.occlusion_strength = mat.occlusion_texture.scale;
        out_mat.emissive_texture = safe_ptr_index(mat.emissive_texture.texture, cdata->textures, cdata->textures_count);
        out_mat.emissive_factor = glm::vec3(
            mat.emissive_factor[0], mat.emissive_factor[1], mat.emissive_factor[2]);

        result.asset.materials.push_back(std::move(out_mat));
    }

    // 7. Meshes & Primitives
    size_t total_vertex_bytes = 0;
    size_t total_index_bytes = 0;
    result.asset.meshes.reserve(cdata->meshes_count);

    for (cgltf_size m = 0; m < cdata->meshes_count; ++m) {
        const cgltf_mesh& cmesh = cdata->meshes[m];
        if (cmesh.primitives_count > limits_.max_primitives_per_mesh) {
            result.error = {LoadErrorCode::ResourceLimitExceeded, LoadStage::GeometryExtraction, "Primitive count exceeds limit", {}};
            return result;
        }

        ModelMesh out_mesh;
        if (cmesh.name) {
            out_mesh.name = cmesh.name;
        }
        out_mesh.morph_weights.assign(cmesh.weights, cmesh.weights + cmesh.weights_count);

        for (cgltf_size p = 0; p < cmesh.primitives_count; ++p) {
            const cgltf_primitive& cprim = cmesh.primitives[p];
            MeshPrimitive out_prim;
            out_prim.topology = map_topology(cprim.type);
            out_prim.material_index = safe_ptr_index(cprim.material, cdata->materials, cdata->materials_count);

            const cgltf_accessor* pos_acc = nullptr;
            const cgltf_accessor* norm_acc = nullptr;
            const cgltf_accessor* uv0_acc = nullptr;
            const cgltf_accessor* tan_acc = nullptr;

            for (cgltf_size a = 0; a < cprim.attributes_count; ++a) {
                const cgltf_attribute& attr = cprim.attributes[a];
                if (attr.type == cgltf_attribute_type_position) {
                    pos_acc = attr.data;
                } else if (attr.type == cgltf_attribute_type_normal) {
                    norm_acc = attr.data;
                } else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) {
                    uv0_acc = attr.data;
                } else if (attr.type == cgltf_attribute_type_tangent) {
                    tan_acc = attr.data;
                }
            }

            if (pos_acc == nullptr) {
                result.error = {LoadErrorCode::InvalidAccessor, LoadStage::GeometryExtraction, "Primitive missing POSITION attribute", {}};
                return result;
            }

            const size_t vcount = pos_acc->count;
            if (vcount > limits_.max_total_vertex_bytes / sizeof(Vertex) ||
                total_vertex_bytes > limits_.max_total_vertex_bytes - vcount * sizeof(Vertex)) {
                result.error = {LoadErrorCode::ResourceLimitExceeded, LoadStage::GeometryExtraction, "Vertex buffer exceeds max_total_vertex_bytes", {}};
                return result;
            }
            total_vertex_bytes += vcount * sizeof(Vertex);

            out_prim.vertices.resize(vcount);
            out_prim.bounds_min = glm::vec3(std::numeric_limits<float>::infinity());
            out_prim.bounds_max = glm::vec3(-std::numeric_limits<float>::infinity());
            bool any_finite_pos = false;

            for (size_t v = 0; v < vcount; ++v) {
                Vertex vert;
                if (!read_accessor_vec3(pos_acc, v, vert.position)) {
                    result.error = {LoadErrorCode::InvalidAccessor, LoadStage::GeometryExtraction, "Failed reading POSITION accessor", {}};
                    return result;
                }
                if (norm_acc != nullptr) {
                    vert.has_normal = read_accessor_vec3(norm_acc, v, vert.normal);
                }
                if (uv0_acc != nullptr) {
                    vert.has_texcoord0 = read_accessor_vec2(uv0_acc, v, vert.texcoord0);
                }
                if (tan_acc != nullptr) {
                    vert.has_tangent = read_accessor_vec4(tan_acc, v, vert.tangent);
                }

                if (is_finite_vec3(vert.position)) {
                    out_prim.bounds_min = glm::min(out_prim.bounds_min, vert.position);
                    out_prim.bounds_max = glm::max(out_prim.bounds_max, vert.position);
                    any_finite_pos = true;
                }
                out_prim.vertices[v] = vert;
            }
            if (!any_finite_pos) {
                out_prim.bounds_min = glm::vec3(0.0f);
                out_prim.bounds_max = glm::vec3(0.0f);
            }

            if (cprim.indices != nullptr) {
                const size_t icount = cprim.indices->count;
                if (icount > limits_.max_total_index_bytes / sizeof(uint32_t) ||
                    total_index_bytes > limits_.max_total_index_bytes - icount * sizeof(uint32_t)) {
                    result.error = {LoadErrorCode::ResourceLimitExceeded, LoadStage::GeometryExtraction, "Index buffer exceeds max_total_index_bytes", {}};
                    return result;
                }
                total_index_bytes += icount * sizeof(uint32_t);
                out_prim.indices_u32.resize(icount);
                for (size_t idx = 0; idx < icount; ++idx) {
                    const cgltf_size val = cgltf_accessor_read_index(cprim.indices, idx);
                    if (val >= vcount) {
                        result.error = {LoadErrorCode::InvalidIndices, LoadStage::GeometryExtraction, "Index out of vertex count range", {}};
                        return result;
                    }
                    if (val > 65535u) {
                        out_prim.has_32bit_indices = true;
                    }
                    out_prim.indices_u32[idx] = static_cast<uint32_t>(val);
                }
            }

            if (cprim.targets_count > 0) {
                result.asset.metadata.has_morph_targets = true;
                out_prim.morph_targets.reserve(cprim.targets_count);
                for (cgltf_size t = 0; t < cprim.targets_count; ++t) {
                    const cgltf_morph_target& ct = cprim.targets[t];
                    MorphTarget mt;
                    for (cgltf_size a = 0; a < ct.attributes_count; ++a) {
                        const cgltf_attribute& attr = ct.attributes[a];
                        if (attr.type == cgltf_attribute_type_position && attr.data) {
                            mt.position_deltas.resize(attr.data->count);
                            for (size_t k = 0; k < attr.data->count; ++k) {
                                read_accessor_vec3(attr.data, k, mt.position_deltas[k]);
                            }
                        } else if (attr.type == cgltf_attribute_type_normal && attr.data) {
                            mt.normal_deltas.resize(attr.data->count);
                            for (size_t k = 0; k < attr.data->count; ++k) {
                                read_accessor_vec3(attr.data, k, mt.normal_deltas[k]);
                            }
                        } else if (attr.type == cgltf_attribute_type_tangent && attr.data) {
                            mt.tangent_deltas.resize(attr.data->count);
                            for (size_t k = 0; k < attr.data->count; ++k) {
                                read_accessor_vec3(attr.data, k, mt.tangent_deltas[k]);
                            }
                        }
                    }
                    out_prim.morph_targets.push_back(std::move(mt));
                }
            }

            out_mesh.primitives.push_back(std::move(out_prim));
        }
        result.asset.meshes.push_back(std::move(out_mesh));
    }

    // 8. Nodes & Hierarchy
    result.asset.nodes.resize(cdata->nodes_count);
    for (cgltf_size i = 0; i < cdata->nodes_count; ++i) {
        const cgltf_node& cnode = cdata->nodes[i];
        ModelNode& node = result.asset.nodes[i];
        if (cnode.name) {
            node.name = cnode.name;
        }
        node.mesh_index = safe_ptr_index(cnode.mesh, cdata->meshes, cdata->meshes_count);
        node.skin_index = safe_ptr_index(cnode.skin, cdata->skins, cdata->skins_count);

        if (cnode.has_matrix) {
            node.has_matrix = true;
            std::memcpy(&node.local_matrix[0][0], cnode.matrix, sizeof(float) * 16);
        } else {
            if (cnode.has_translation) {
                node.translation = glm::vec3(cnode.translation[0], cnode.translation[1], cnode.translation[2]);
            }
            if (cnode.has_rotation) {
                node.rotation = glm::quat(
                    cnode.rotation[3], cnode.rotation[0],
                    cnode.rotation[1], cnode.rotation[2]);
            }
            if (cnode.has_scale) {
                node.scale = glm::vec3(cnode.scale[0], cnode.scale[1], cnode.scale[2]);
            }
            const glm::mat4 t = glm::translate(glm::mat4(1.0f), node.translation);
            const glm::mat4 r = glm::mat4_cast(node.rotation);
            const glm::mat4 s = glm::scale(glm::mat4(1.0f), node.scale);
            node.local_matrix = t * r * s;
        }

        for (cgltf_size ch = 0; ch < cnode.children_count; ++ch) {
            const int32_t child_idx = safe_ptr_index(cnode.children[ch], cdata->nodes, cdata->nodes_count);
            if (child_idx < 0) {
                result.error = {LoadErrorCode::InvalidNodeReference, LoadStage::SceneGraph, "Invalid child node reference", {}};
                return result;
            }
            node.children.push_back(child_idx);
            result.asset.nodes[static_cast<size_t>(child_idx)].parent_index = static_cast<int32_t>(i);
        }
    }

    // 9. Scenes & World Transforms
    result.asset.scenes.reserve(cdata->scenes_count);
    for (cgltf_size s = 0; s < cdata->scenes_count; ++s) {
        const cgltf_scene& cscene = cdata->scenes[s];
        ModelScene out_scene;
        if (cscene.name) {
            out_scene.name = cscene.name;
        }
        for (cgltf_size r = 0; r < cscene.nodes_count; ++r) {
            const int32_t root_idx = safe_ptr_index(cscene.nodes[r], cdata->nodes, cdata->nodes_count);
            if (root_idx < 0) {
                result.error = {LoadErrorCode::InvalidNodeReference, LoadStage::SceneGraph, "Scene root node out of bounds", {}};
                return result;
            }
            out_scene.root_nodes.push_back(root_idx);
        }
        result.asset.scenes.push_back(std::move(out_scene));
    }

    if (cdata->scene != nullptr) {
        const int32_t def_idx = safe_ptr_index(cdata->scene, cdata->scenes, cdata->scenes_count);
        result.asset.default_scene = def_idx >= 0 ? def_idx : 0;
    }

    auto propagate_transforms = [&](auto& self, int32_t node_idx, const glm::mat4& parent_world, uint32_t depth) -> bool {
        if (depth > limits_.max_hierarchy_depth) {
            result.error = {LoadErrorCode::ResourceLimitExceeded, LoadStage::SceneGraph, "Node hierarchy depth limit exceeded", {}};
            return false;
        }
        if (node_idx < 0 || static_cast<size_t>(node_idx) >= result.asset.nodes.size()) {
            result.error = {LoadErrorCode::InvalidNodeReference, LoadStage::SceneGraph, "Node index out of range", {}};
            return false;
        }
        ModelNode& node = result.asset.nodes[static_cast<size_t>(node_idx)];
        node.world_matrix = parent_world * node.local_matrix;
        for (int32_t child : node.children) {
            if (!self(self, child, node.world_matrix, depth + 1u)) {
                return false;
            }
        }
        return true;
    };

    if (!result.asset.scenes.empty()) {
        const size_t def_s = static_cast<size_t>(std::max(0, result.asset.default_scene));
        const ModelScene& active_scene = result.asset.scenes[std::min(def_s, result.asset.scenes.size() - 1u)];
        for (int32_t root_idx : active_scene.root_nodes) {
            if (!propagate_transforms(propagate_transforms, root_idx, glm::mat4(1.0f), 0u)) {
                return result;
            }
        }
    }

    // 10. Skins
    if (cdata->skins_count > 0) {
        result.asset.metadata.has_skins = true;
        result.asset.metadata.deferred_features.push_back("Skeletal skinning GPU playback deferred to Renderer stage");
        result.asset.skins.reserve(cdata->skins_count);
        for (cgltf_size i = 0; i < cdata->skins_count; ++i) {
            const cgltf_skin& cskin = cdata->skins[i];
            ModelSkin skin;
            if (cskin.name) {
                skin.name = cskin.name;
            }
            skin.skeleton_root_node = safe_ptr_index(cskin.skeleton, cdata->nodes, cdata->nodes_count);
            skin.joint_nodes.reserve(cskin.joints_count);
            for (cgltf_size j = 0; j < cskin.joints_count; ++j) {
                skin.joint_nodes.push_back(safe_ptr_index(cskin.joints[j], cdata->nodes, cdata->nodes_count));
            }
            if (cskin.inverse_bind_matrices != nullptr) {
                skin.inverse_bind_matrices.resize(cskin.inverse_bind_matrices->count);
                for (cgltf_size j = 0; j < cskin.inverse_bind_matrices->count; ++j) {
                    float m[16]{};
                    if (cgltf_accessor_read_float(cskin.inverse_bind_matrices, j, m, 16)) {
                        std::memcpy(&skin.inverse_bind_matrices[j][0][0], m, sizeof(float) * 16);
                    }
                }
            }
            result.asset.skins.push_back(std::move(skin));
        }
    }

    // 11. Animations
    if (cdata->animations_count > 0) {
        result.asset.metadata.has_animations = true;
        result.asset.metadata.deferred_features.push_back("Animation playback/sampling loop deferred to Renderer stage");
        result.asset.animations.reserve(cdata->animations_count);
        for (cgltf_size i = 0; i < cdata->animations_count; ++i) {
            const cgltf_animation& canim = cdata->animations[i];
            AnimationClip clip;
            if (canim.name) {
                clip.name = canim.name;
            }
            for (cgltf_size ch = 0; ch < canim.channels_count; ++ch) {
                const cgltf_animation_channel& cch = canim.channels[ch];
                if (cch.sampler == nullptr || cch.sampler->input == nullptr || cch.sampler->output == nullptr) {
                    continue;
                }
                AnimationChannel out_ch;
                out_ch.target_node = safe_ptr_index(cch.target_node, cdata->nodes, cdata->nodes_count);
                switch (cch.target_path) {
                    case cgltf_animation_path_type_translation: out_ch.path = AnimationPath::Translation; break;
                    case cgltf_animation_path_type_rotation: out_ch.path = AnimationPath::Rotation; break;
                    case cgltf_animation_path_type_scale: out_ch.path = AnimationPath::Scale; break;
                    case cgltf_animation_path_type_weights: out_ch.path = AnimationPath::Weights; break;
                    default: out_ch.path = AnimationPath::Unknown; break;
                }
                switch (cch.sampler->interpolation) {
                    case cgltf_interpolation_type_linear: out_ch.interpolation = AnimationInterpolation::Linear; break;
                    case cgltf_interpolation_type_step: out_ch.interpolation = AnimationInterpolation::Step; break;
                    case cgltf_interpolation_type_cubic_spline: out_ch.interpolation = AnimationInterpolation::CubicSpline; break;
                    default: out_ch.interpolation = AnimationInterpolation::Linear; break;
                }

                const size_t n_keys = cch.sampler->input->count;
                out_ch.timestamps.resize(n_keys);
                float max_t = 0.0f;
                for (size_t k = 0; k < n_keys; ++k) {
                    float t = 0.0f;
                    cgltf_accessor_read_float(cch.sampler->input, k, &t, 1);
                    out_ch.timestamps[k] = t;
                    if (std::isfinite(t)) {
                        max_t = std::max(max_t, t);
                    }
                }
                clip.duration_seconds = std::max(clip.duration_seconds, max_t);

                const size_t n_vals = cch.sampler->output->count;
                out_ch.values.resize(n_vals);
                for (size_t k = 0; k < n_vals; ++k) {
                    glm::vec4 v(0.0f);
                    read_accessor_vec4(cch.sampler->output, k, v);
                    out_ch.values[k] = v;
                }
                clip.channels.push_back(std::move(out_ch));
            }
            result.asset.animations.push_back(std::move(clip));
        }
    }

    // 12. Bounds
    glm::vec3 min_b(std::numeric_limits<float>::infinity());
    glm::vec3 max_b(-std::numeric_limits<float>::infinity());
    for (const auto& node : result.asset.nodes) {
        if (node.mesh_index < 0 || static_cast<size_t>(node.mesh_index) >= result.asset.meshes.size()) {
            continue;
        }
        const auto& mesh = result.asset.meshes[static_cast<size_t>(node.mesh_index)];
        for (const auto& prim : mesh.primitives) {
            if (prim.vertices.empty()) {
                continue;
            }
            const glm::vec3 corners[8] = {
                {prim.bounds_min.x, prim.bounds_min.y, prim.bounds_min.z},
                {prim.bounds_max.x, prim.bounds_min.y, prim.bounds_min.z},
                {prim.bounds_min.x, prim.bounds_max.y, prim.bounds_min.z},
                {prim.bounds_max.x, prim.bounds_max.y, prim.bounds_min.z},
                {prim.bounds_min.x, prim.bounds_min.y, prim.bounds_max.z},
                {prim.bounds_max.x, prim.bounds_min.y, prim.bounds_max.z},
                {prim.bounds_min.x, prim.bounds_max.y, prim.bounds_max.z},
                {prim.bounds_max.x, prim.bounds_max.y, prim.bounds_max.z},
            };
            for (const auto& c : corners) {
                const glm::vec3 wc = glm::vec3(node.world_matrix * glm::vec4(c, 1.0f));
                if (is_finite_vec3(wc)) {
                    min_b = glm::min(min_b, wc);
                    max_b = glm::max(max_b, wc);
                    result.asset.bounds.valid = true;
                }
            }
        }
    }
    if (result.asset.bounds.valid) {
        result.asset.bounds.min = min_b;
        result.asset.bounds.max = max_b;
    }

    if (result.asset.metadata.has_sparse_accessors) {
        result.asset.metadata.deferred_features.push_back("Sparse accessor unpacking relies on cgltf_accessor_read_* helpers");
    }

    return result;
}

ModelLoadResult GlbAssetLoader::load_from_vfs(
    const IVfsSource& vfs,
    const std::string& asset_path) const {
    std::vector<uint8_t> bytes;
    const ModelLoadError err = vfs.read_file(asset_path, limits_.max_file_bytes, bytes);
    if (!err.ok()) {
        ModelLoadResult res;
        res.error = err;
        return res;
    }
    return load_from_memory(bytes.data(), bytes.size(), asset_path, &vfs, asset_path);
}

ModelLoadResult GlbAssetLoader::load_from_file(const std::string& file_path) const {
    const std::filesystem::path p(file_path);
    const std::string root = p.has_parent_path() ? p.parent_path().string() : ".";
    const std::string name = p.filename().string();
    SandboxedFileVfs vfs(root);
    return load_from_vfs(vfs, name);
}

} // namespace aicha::glb
