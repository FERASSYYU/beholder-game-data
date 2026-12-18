#include "aicha/glb/glb_gles2_bridge.hpp"

namespace aicha::glb {

Gles2UploadPlan build_gles2_upload_plan(
    const ModelAsset& asset,
    const Gles2Capabilities& caps) {
    Gles2UploadPlan plan;

    for (size_t m = 0; m < asset.meshes.size(); ++m) {
        const ModelMesh& mesh = asset.meshes[m];
        for (size_t p = 0; p < mesh.primitives.size(); ++p) {
            const MeshPrimitive& prim = mesh.primitives[p];
            Gles2PrimitiveUploadPlan entry;
            entry.mesh_index = m;
            entry.primitive_index = p;
            entry.index_count = prim.indices_u32.size();
            entry.requires_32bit_indices = prim.has_32bit_indices;

            if (prim.has_32bit_indices && !caps.has_element_index_uint) {
                entry.needs_index_split_or_16bit_fallback = true;
                entry.note = "Requires GL_OES_element_index_uint; split or remap to 16-bit before glDrawElements";
                plan.compatible_without_splitting = false;
                plan.warnings.push_back(entry.note);
            }
            plan.primitives.push_back(std::move(entry));
        }
    }

    for (size_t i = 0; i < asset.images.size(); ++i) {
        const ImageAsset& img = asset.images[i];
        if (!img.decoded) {
            continue;
        }
        if (img.width > caps.max_texture_size || img.height > caps.max_texture_size) {
            plan.compatible_without_splitting = false;
            plan.warnings.push_back(
                "Image #" + std::to_string(i) + " exceeds GL_MAX_TEXTURE_SIZE; downsample before upload");
        }
    }

    return plan;
}

} // namespace aicha::glb
