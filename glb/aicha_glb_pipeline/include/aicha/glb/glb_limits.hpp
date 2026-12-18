#pragma once

#include <cstddef>
#include <cstdint>

namespace aicha::glb {

struct ModelLimits {
    size_t max_file_bytes{64u * 1024u * 1024u};
    size_t max_total_vertex_bytes{128u * 1024u * 1024u};
    size_t max_total_index_bytes{64u * 1024u * 1024u};
    uint32_t max_image_width{4096u};
    uint32_t max_image_height{4096u};
    size_t max_decoded_image_bytes{32u * 1024u * 1024u};
    size_t max_meshes{4096u};
    size_t max_primitives_per_mesh{256u};
    size_t max_nodes{16384u};
    size_t max_materials{2048u};
    size_t max_textures{2048u};
    size_t max_images{2048u};
    size_t max_skins{512u};
    size_t max_animations{512u};
    uint32_t max_hierarchy_depth{256u};
    bool allow_external_uris{true};
    bool strict_validation{true};
};

} // namespace aicha::glb
