#pragma once

#include "aicha/glb/glb_types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace aicha::glb {

struct Gles2Capabilities {
    int32_t max_texture_size{2048};
    bool has_element_index_uint{false};
    bool has_vertex_array_object{false};
};

struct Gles2PrimitiveUploadPlan {
    size_t mesh_index{0};
    size_t primitive_index{0};
    bool needs_index_split_or_16bit_fallback{false};
    bool requires_32bit_indices{false};
    size_t index_count{0};
    std::string note;
};

struct Gles2UploadPlan {
    std::vector<Gles2PrimitiveUploadPlan> primitives;
    std::vector<std::string> warnings;
    bool compatible_without_splitting{true};
};

Gles2UploadPlan build_gles2_upload_plan(
    const ModelAsset& asset,
    const Gles2Capabilities& caps);

} // namespace aicha::glb
