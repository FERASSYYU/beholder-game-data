#include "world_renderer.hpp"

#include <cstdio>
#include <cstring>

#include <glm/gtc/type_ptr.hpp>

namespace aicha::world {

namespace {

constexpr const char* kVertexSrc =
    "attribute vec3 a_pos;\n"
    "attribute vec3 a_nrm;\n"
    "uniform mat4 u_mvp;\n"
    "uniform mat4 u_model;\n"
    "varying vec3 v_nrm;\n"
    "void main() {\n"
    "  gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
    "  v_nrm = mat3(u_model) * a_nrm;\n"
    "}\n";

constexpr const char* kFragmentSrc =
    "precision mediump float;\n"
    "varying vec3 v_nrm;\n"
    "uniform vec4 u_color;\n"
    "uniform vec3 u_light;\n"
    "void main() {\n"
    "  vec3 n = normalize(v_nrm);\n"
    "  float d = max(dot(n, normalize(u_light)), 0.0);\n"
    "  gl_FragColor = vec4(u_color.rgb * (0.30 + 0.70 * d), u_color.a);\n"
    "}\n";

GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {0};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::printf("world: shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

WorldRenderer::~WorldRenderer() {
    for (Model& m : models_) {
        for (GpuPrimitive& p : m.prims) {
            if (p.vbo) glDeleteBuffers(1, &p.vbo);
            if (p.ibo) glDeleteBuffers(1, &p.ibo);
        }
    }
    if (program_) glDeleteProgram(program_);
}

bool WorldRenderer::init() {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertexSrc);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragmentSrc);
    if (!vs || !fs) return false;
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glBindAttribLocation(program_, 0, "a_pos");
    glBindAttribLocation(program_, 1, "a_nrm");
    glLinkProgram(program_);
    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!ok) {
        std::printf("world: program link failed\n");
        return false;
    }
    loc_mvp_ = glGetUniformLocation(program_, "u_mvp");
    loc_model_ = glGetUniformLocation(program_, "u_model");
    loc_color_ = glGetUniformLocation(program_, "u_color");
    loc_light_ = glGetUniformLocation(program_, "u_light");
    return true;
}

int WorldRenderer::add_model(const std::string& name, const aicha::glb::ModelAsset& asset) {
    Model model;
    model.name = name;
    model.box = compute_model_box(asset);
    if (asset.materials.size() > 0) {
        for (const auto& m : asset.materials) if (m.base_color_texture >= 0) stats_.textured_materials++;
    }

    for (const FlatPrimitive& fp : flatten_model(asset)) {
        const aicha::glb::MeshPrimitive& prim = *fp.prim;
        if (prim.topology != aicha::glb::PrimitiveTopology::Triangles || prim.vertices.empty()) {
            stats_.primitives_skipped++;
            continue;
        }
        if (prim.vertices.size() > 65536) {
            stats_.primitives_skipped++;
            continue;
        }
        // Interleave position and normal, 6 floats per vertex.
        std::vector<float> interleaved;
        interleaved.reserve(prim.vertices.size() * 6);
        for (const aicha::glb::Vertex& v : prim.vertices) {
            interleaved.push_back(v.position.x);
            interleaved.push_back(v.position.y);
            interleaved.push_back(v.position.z);
            const glm::vec3 n = v.has_normal ? v.normal : glm::vec3(0.0f, 1.0f, 0.0f);
            interleaved.push_back(n.x);
            interleaved.push_back(n.y);
            interleaved.push_back(n.z);
        }
        // 16-bit indices: the source indices, or a sequence for non-indexed primitives.
        std::vector<uint16_t> indices;
        bool valid = true;
        if (!prim.indices_u32.empty()) {
            indices.reserve(prim.indices_u32.size());
            for (uint32_t idx : prim.indices_u32) {
                if (idx >= prim.vertices.size()) { valid = false; break; }
                indices.push_back(static_cast<uint16_t>(idx));
            }
        } else {
            for (size_t i = 0; i < prim.vertices.size(); ++i) indices.push_back(static_cast<uint16_t>(i));
        }
        if (!valid || indices.size() < 3) {
            stats_.primitives_skipped++;
            continue;
        }

        GpuPrimitive gp;
        gp.local = fp.local;
        std::memcpy(gp.color, fp.color, sizeof(gp.color));
        gp.index_count = static_cast<GLsizei>(indices.size());
        const GLsizeiptr vbytes = static_cast<GLsizeiptr>(interleaved.size() * sizeof(float));
        const GLsizeiptr ibytes = static_cast<GLsizeiptr>(indices.size() * sizeof(uint16_t));
        glGenBuffers(1, &gp.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, gp.vbo);
        glBufferData(GL_ARRAY_BUFFER, vbytes, interleaved.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &gp.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gp.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, ibytes, indices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

        stats_.gpu_bytes += static_cast<size_t>(vbytes + ibytes);
        stats_.triangles_uploaded += indices.size() / 3;
        stats_.vertices_uploaded += prim.vertices.size();
        stats_.primitives_uploaded++;
        model.prims.push_back(gp);
    }

    if (model.prims.empty()) return -1;
    models_.push_back(std::move(model));
    stats_.models = models_.size();
    return static_cast<int>(models_.size() - 1);
}

void WorldRenderer::add_instance(int model, const glm::mat4& world) {
    if (model < 0 || static_cast<size_t>(model) >= models_.size()) return;
    const ModelBox& box = models_[static_cast<size_t>(model)].box;
    const glm::vec3 local_center = 0.5f * (box.min + box.max);
    Instance inst;
    inst.model = model;
    inst.world = world;
    inst.center = glm::vec3(world * glm::vec4(local_center, 1.0f));
    instances_.push_back(inst);
    stats_.instances = instances_.size();
}

void WorldRenderer::draw(int drawable_w, int drawable_h, const glm::mat4& view, const glm::mat4& proj,
                         const glm::vec3& eye, float max_distance) {
    if (program_ == 0 || drawable_w <= 0 || drawable_h <= 0) return;
    glEnable(GL_DEPTH_TEST);
    glViewport(0, 0, drawable_w, drawable_h);
    glClearColor(0.55f, 0.72f, 0.90f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program_);

    const glm::mat4 vp = proj * view;
    const glm::vec3 light(0.4f, 1.0f, 0.6f);
    glUniform3f(loc_light_, light.x, light.y, light.z);

    stats_.draw_calls = 0;
    stats_.triangles_drawn = 0;
    stats_.culled_instances = 0;
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    for (const Instance& inst : instances_) {
        if (glm::distance(inst.center, eye) > max_distance) {
            stats_.culled_instances++;
            continue;
        }
        for (const GpuPrimitive& p : models_[static_cast<size_t>(inst.model)].prims) {
            const glm::mat4 model = inst.world * p.local;
            const glm::mat4 mvp = vp * model;
            glUniformMatrix4fv(loc_mvp_, 1, GL_FALSE, glm::value_ptr(mvp));
            glUniformMatrix4fv(loc_model_, 1, GL_FALSE, glm::value_ptr(model));
            glUniform4fv(loc_color_, 1, p.color);
            glBindBuffer(GL_ARRAY_BUFFER, p.vbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, p.ibo);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(0));
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                  reinterpret_cast<void*>(3 * sizeof(float)));
            glDrawElements(GL_TRIANGLES, p.index_count, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(0));
            stats_.draw_calls++;
            stats_.triangles_drawn += static_cast<size_t>(p.index_count) / 3;
        }
    }
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
}

} // namespace aicha::world
