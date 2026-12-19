#pragma once

// GLES 2.0 renderer for the cabin world (GLSL ES 1.00 only).
// - Geometry is shared: every mesh primitive is uploaded once, and each scene node that
//   references it becomes a draw item with its own world matrix (no duplicate buffers).
// - Base color textures are uploaded once per glTF texture as RGBA8 (power-of-two sizes get mipmaps).
// - Opaque and mask materials draw first, blended materials after, back to front.
// - Frustum culling uses each draw item's world-space AABB.
// - Sky gradient, Lambert lighting with a hemisphere ambient term, and exponential fog.

#include <cstddef>
#include <vector>

#include <GLES2/gl2.h>
#include <glm/glm.hpp>

#include "aicha/glb/glb_types.hpp"
#include "world_model.hpp"

namespace aicha::cabin {

using aicha::world::FlatPrimitive;

struct RenderStats {
    size_t unique_primitives = 0;   // GPU geometry buffers
    size_t draw_items = 0;          // node instances
    size_t vertices = 0;            // unique vertices uploaded
    size_t triangles = 0;           // unique triangles uploaded
    size_t triangles_per_frame = 0; // drawn after culling
    size_t draw_calls = 0;          // per frame, after culling
    size_t culled = 0;              // per frame
    size_t textures = 0;            // uploaded GL textures (from glTF textures)
    size_t texture_bytes = 0;       // including mip levels when generated
    size_t vertex_index_bytes = 0;  // GPU bytes for vertex and index buffers
    size_t blended_draws = 0;
};

struct Lighting {
    glm::vec3 sun_dir{glm::normalize(glm::vec3(0.45f, 0.80f, 0.35f))};
    glm::vec3 sun_color{1.05f, 0.98f, 0.88f};
    glm::vec3 sky_ambient{0.34f, 0.40f, 0.48f};
    glm::vec3 ground_ambient{0.20f, 0.18f, 0.14f};
    glm::vec3 fog_color{0.62f, 0.72f, 0.80f};
    float fog_density = 0.0115f;    // reaches about 95% fog at 150 m
    glm::vec3 sky_top{0.30f, 0.52f, 0.82f};
};

class CabinRenderer {
public:
    CabinRenderer() = default;
    ~CabinRenderer();
    CabinRenderer(const CabinRenderer&) = delete;
    CabinRenderer& operator=(const CabinRenderer&) = delete;

    bool init();
    // Uploads the asset's textures and the geometry of every flattened primitive.
    // Frees the CPU copies of decoded texture pixels after upload.
    bool upload(aicha::glb::ModelAsset& asset, const std::vector<FlatPrimitive>& flat);
    // Deletes all GL objects created by upload(). Safe to call repeatedly.
    void release();
    // Drops GL handles without deleting them (after the EGL context was lost).
    void forget_gl_handles();

    void draw(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye,
              int drawable_w, int drawable_h, const Lighting& light, float max_distance);

    const RenderStats& stats() const { return stats_; }
    bool ready() const { return program_ != 0 && sky_program_ != 0; }
    // True when the GL objects still exist in the current context (false after a context loss).
    bool gl_objects_valid() const;

private:
    struct Geometry {
        GLuint vbo = 0, ibo = 0;
        GLsizei index_count = 0;
        glm::vec3 lmin{0.0f}, lmax{0.0f};
    };
    struct DrawItem {
        int geometry = -1;
        glm::mat4 world{1.0f};
        glm::vec4 color{1.0f};
        GLuint texture = 0;
        int alpha_mode = 0;      // 0 opaque, 1 mask, 2 blend
        float alpha_cutoff = 0.5f;
        bool double_sided = false;
        glm::vec3 wmin{0.0f}, wmax{0.0f};
        glm::vec3 center{0.0f};
    };

    bool build_programs();
    int build_geometry(const aicha::glb::MeshPrimitive& prim);
    GLuint make_texture(const aicha::glb::ImageAsset& img, bool repeat);
    bool frustum_visible(const glm::vec3& mn, const glm::vec3& mx) const;
    void extract_planes(const glm::mat4& vp);

    std::vector<Geometry> geometry_;
    std::vector<GLuint> textures_;               // indexed by glTF texture index (+1 offset not used)
    std::vector<int> texture_slot_;              // glTF texture index -> slot in textures_, -1 if none
    std::vector<DrawItem> items_;
    std::vector<size_t> opaque_order_, blend_order_;
    GLuint white_texture_ = 0;
    GLuint program_ = 0, sky_program_ = 0, sky_vbo_ = 0;
    GLint loc_mvp_ = -1, loc_model_ = -1, loc_color_ = -1, loc_tex_ = -1, loc_eye_ = -1;
    GLint loc_sun_ = -1, loc_sun_col_ = -1, loc_sky_amb_ = -1, loc_gnd_amb_ = -1, loc_fog_ = -1;
    GLint loc_fog_density_ = -1, loc_cutoff_ = -1, loc_use_cutoff_ = -1;
    GLint loc_sky_top_ = -1, loc_sky_hor_ = -1, loc_sky_pos_ = -1;
    glm::vec4 planes_[6];
    RenderStats stats_;
};

} // namespace aicha::cabin
