#pragma once

// OpenGL ES 2.0 renderer for models produced by aicha::glb::GlbAssetLoader.
// Uses only GLES 2.0 features: VBO/IBO, 16-bit indices, a Lambert shader.

#include "aicha/glb/glb_types.hpp"

#include <GLES2/gl2.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aicha::viewer {

struct ModelStats {
    size_t meshes = 0;
    size_t primitives = 0;
    size_t vertices = 0;
    size_t triangles = 0;
    size_t materials = 0;
    size_t textures = 0;
    size_t images = 0;
    size_t nodes = 0;
    size_t draw_calls = 0;     // primitives referenced by the scene graph
    size_t skipped_primitives = 0;
    size_t gpu_bytes = 0;      // bytes uploaded to VBO/IBO
    size_t gpu_bytes_uploaded_total = 0;
    double load_ms = 0.0;
    double upload_ms = 0.0;
    std::vector<std::string> warnings;
};

class GlbViewer {
public:
    GlbViewer() = default;
    ~GlbViewer();
    GlbViewer(const GlbViewer&) = delete;
    GlbViewer& operator=(const GlbViewer&) = delete;

    // Creates the shader program and the drawing state. Call once after the GL context exists.
    bool init();

    // Replaces the displayed model. Old GPU buffers are released first.
    bool set_model(const aicha::glb::ModelAsset& asset, ModelStats stats);

    void release_model();

    // Draws the current model rotating around its bounds for the given time (seconds).
    void draw(int drawable_w, int drawable_h, float time_seconds);

    [[nodiscard]] const ModelStats& stats() const noexcept { return stats_; }
    [[nodiscard]] bool has_model() const noexcept { return !prims_.empty(); }

private:
    struct GpuPrimitive {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLsizei index_count = 0;
        float color[4] = {0.8f, 0.8f, 0.8f, 1.0f};
        float model[16] = {};   // column-major world matrix of the owning node
    };

    void collect_nodes(const aicha::glb::ModelAsset& asset, int32_t node_index, const float* parent);
    bool upload_primitive(const aicha::glb::ModelAsset& asset, const aicha::glb::MeshPrimitive& prim,
                          const float* world, const float* color);

    GLuint program_ = 0;
    GLint loc_pos_ = -1, loc_nrm_ = -1, loc_mvp_ = -1, loc_model_ = -1, loc_color_ = -1, loc_light_ = -1;
    std::vector<GpuPrimitive> prims_;
    ModelStats stats_;
    float center_[3] = {0, 0, 0};
    float radius_ = 1.0f;
};

} // namespace aicha::viewer
