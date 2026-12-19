#pragma once

// GLES 2.0 renderer for the prototype world. Each model is uploaded once (node transforms are
// baked into its primitives); instances reference a model with a world matrix.
// Limits follow the GLB pipeline: triangle primitives only, at most 65536 vertices per primitive.

#include <cstddef>
#include <string>
#include <vector>

#include <GLES2/gl2.h>
#include <glm/glm.hpp>

#include "aicha/glb/glb_types.hpp"
#include "world_layout.hpp"
#include "world_model.hpp"

namespace aicha::world {

struct WorldStats {
    size_t models = 0;
    size_t instances = 0;
    size_t primitives_uploaded = 0;
    size_t primitives_skipped = 0;
    size_t triangles_uploaded = 0;
    size_t vertices_uploaded = 0;
    size_t gpu_bytes = 0;
    size_t draw_calls = 0;         // per frame, after culling
    size_t triangles_drawn = 0;    // per frame, after culling
    size_t culled_instances = 0;   // per frame
    size_t textured_materials = 0; // models with base color textures (not sampled yet)
};

class WorldRenderer {
public:
    WorldRenderer() = default;
    ~WorldRenderer();
    WorldRenderer(const WorldRenderer&) = delete;
    WorldRenderer& operator=(const WorldRenderer&) = delete;

    bool init();
    // Uploads one model. Returns its index, or -1 if nothing could be uploaded.
    int add_model(const std::string& name, const aicha::glb::ModelAsset& asset);
    void add_instance(int model, const glm::mat4& world);
    // Draws every instance inside max_distance of the eye.
    void draw(int drawable_w, int drawable_h, const glm::mat4& view, const glm::mat4& proj,
              const glm::vec3& eye, float max_distance);
    void clear_instances() { instances_.clear(); stats_.instances = 0; }

    const WorldStats& stats() const { return stats_; }

private:
    struct GpuPrimitive {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLsizei index_count = 0;
        glm::mat4 local{1.0f};
        float color[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    };
    struct Model {
        std::string name;
        ModelBox box;
        std::vector<GpuPrimitive> prims;
    };
    struct Instance {
        int model;
        glm::mat4 world;
        glm::vec3 center;   // world-space center, for culling
    };

    std::vector<Model> models_;
    std::vector<Instance> instances_;
    WorldStats stats_;
    GLuint program_ = 0;
    GLint loc_mvp_ = -1, loc_model_ = -1, loc_color_ = -1, loc_light_ = -1;
};

} // namespace aicha::world
