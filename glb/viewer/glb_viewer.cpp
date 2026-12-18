#include "glb_viewer.hpp"

#include "aicha/glb/glb_gles2_bridge.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace aicha::viewer {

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
    "  gl_FragColor = vec4(u_color.rgb * (0.25 + 0.75 * d), u_color.a);\n"
    "}\n";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::printf("GLB viewer: shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

void mat4_identity(float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

} // namespace

GlbViewer::~GlbViewer() {
    release_model();
    if (program_) glDeleteProgram(program_);
}

bool GlbViewer::init() {
    GLuint vs = compile(GL_VERTEX_SHADER, kVertexSrc);
    GLuint fs = compile(GL_FRAGMENT_SHADER, kFragmentSrc);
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
        std::printf("GLB viewer: program link failed\n");
        return false;
    }
    loc_mvp_ = glGetUniformLocation(program_, "u_mvp");
    loc_model_ = glGetUniformLocation(program_, "u_model");
    loc_color_ = glGetUniformLocation(program_, "u_color");
    loc_light_ = glGetUniformLocation(program_, "u_light");
    return true;
}

void GlbViewer::release_model() {
    for (GpuPrimitive& p : prims_) {
        if (p.vbo) glDeleteBuffers(1, &p.vbo);
        if (p.ibo) glDeleteBuffers(1, &p.ibo);
    }
    prims_.clear();
    stats_ = ModelStats{};
}

bool GlbViewer::upload_primitive(const aicha::glb::ModelAsset& asset, const aicha::glb::MeshPrimitive& prim,
                                 const float* world, const float* color) {
    (void)asset;
    if (prim.topology != aicha::glb::PrimitiveTopology::Triangles || prim.vertices.empty()) {
        stats_.skipped_primitives++;
        return false;
    }
    if (prim.vertices.size() > 65536) {
        stats_.skipped_primitives++;
        stats_.warnings.push_back("primitive has more than 65536 vertices; 16-bit indices cannot address it");
        return false;
    }

    // Interleave position + normal (6 floats per vertex).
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

    // Indices: use the source indices, or a sequential list for non-indexed primitives.
    std::vector<uint16_t> indices16;
    if (!prim.indices_u32.empty()) {
        indices16.reserve(prim.indices_u32.size());
        for (uint32_t idx : prim.indices_u32) {
            if (idx >= prim.vertices.size()) {
                stats_.skipped_primitives++;
                stats_.warnings.push_back("index out of range; primitive skipped");
                return false;
            }
            indices16.push_back(static_cast<uint16_t>(idx));
        }
    } else {
        indices16.reserve(prim.vertices.size());
        for (size_t i = 0; i < prim.vertices.size(); ++i) indices16.push_back(static_cast<uint16_t>(i));
    }
    if (indices16.size() < 3) {
        stats_.skipped_primitives++;
        return false;
    }

    GpuPrimitive gp;
    std::memcpy(gp.model, world, 16 * sizeof(float));
    std::memcpy(gp.color, color, 4 * sizeof(float));
    gp.index_count = static_cast<GLsizei>(indices16.size());

    const GLsizeiptr vbytes = static_cast<GLsizeiptr>(interleaved.size() * sizeof(float));
    const GLsizeiptr ibytes = static_cast<GLsizeiptr>(indices16.size() * sizeof(uint16_t));
    glGenBuffers(1, &gp.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, gp.vbo);
    glBufferData(GL_ARRAY_BUFFER, vbytes, interleaved.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &gp.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gp.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, ibytes, indices16.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    stats_.gpu_bytes += static_cast<size_t>(vbytes + ibytes);
    stats_.gpu_bytes_uploaded_total += static_cast<size_t>(vbytes + ibytes);
    stats_.triangles += indices16.size() / 3;
    stats_.draw_calls++;
    prims_.push_back(gp);
    return true;
}

void GlbViewer::collect_nodes(const aicha::glb::ModelAsset& asset, int32_t node_index, const float* parent) {
    if (node_index < 0 || static_cast<size_t>(node_index) >= asset.nodes.size()) return;
    const aicha::glb::ModelNode& node = asset.nodes[static_cast<size_t>(node_index)];

    glm::mat4 local = node.has_matrix
        ? node.local_matrix
        : glm::translate(glm::mat4(1.0f), node.translation) * glm::mat4_cast(node.rotation) *
              glm::scale(glm::mat4(1.0f), node.scale);
    glm::mat4 parent_m = glm::make_mat4(parent);
    glm::mat4 world = parent_m * local;
    float world_arr[16];
    std::memcpy(world_arr, glm::value_ptr(world), sizeof(world_arr));

    if (node.mesh_index >= 0 && static_cast<size_t>(node.mesh_index) < asset.meshes.size()) {
        const aicha::glb::ModelMesh& mesh = asset.meshes[static_cast<size_t>(node.mesh_index)];
        for (const aicha::glb::MeshPrimitive& prim : mesh.primitives) {
            float color[4] = {0.8f, 0.8f, 0.8f, 1.0f};
            if (prim.material_index >= 0 && static_cast<size_t>(prim.material_index) < asset.materials.size()) {
                const glm::vec4& c = asset.materials[static_cast<size_t>(prim.material_index)].base_color_factor;
                color[0] = c.r; color[1] = c.g; color[2] = c.b; color[3] = c.a;
            }
            upload_primitive(asset, prim, world_arr, color);
        }
    }
    for (int32_t child : node.children) collect_nodes(asset, child, world_arr);
}

bool GlbViewer::set_model(const aicha::glb::ModelAsset& asset, ModelStats stats) {
    release_model();
    stats_ = stats;
    stats_.meshes = asset.meshes.size();
    stats_.materials = asset.materials.size();
    stats_.textures = asset.textures.size();
    stats_.images = asset.images.size();
    stats_.nodes = asset.nodes.size();
    for (const auto& m : asset.meshes) {
        stats_.primitives += m.primitives.size();
        for (const auto& p : m.primitives) stats_.vertices += p.vertices.size();
    }

    // Report GLES 2.0 feasibility from the reader's own upload plan.
    aicha::glb::Gles2Capabilities caps;
    caps.has_element_index_uint = false;
    const aicha::glb::Gles2UploadPlan plan = aicha::glb::build_gles2_upload_plan(asset, caps);
    for (const std::string& w : plan.warnings) stats_.warnings.push_back(w);

    // Compute bounds for the camera.
    glm::vec3 bmin(std::numeric_limits<float>::infinity());
    glm::vec3 bmax(-std::numeric_limits<float>::infinity());
    if (asset.bounds.valid) {
        bmin = asset.bounds.min;
        bmax = asset.bounds.max;
    } else {
        for (const auto& m : asset.meshes)
            for (const auto& p : m.primitives) {
                bmin = glm::min(bmin, p.bounds_min);
                bmax = glm::max(bmax, p.bounds_max);
            }
    }
    if (!(bmin.x <= bmax.x)) {
        bmin = glm::vec3(-1.0f);
        bmax = glm::vec3(1.0f);
    }
    const glm::vec3 c = 0.5f * (bmin + bmax);
    center_[0] = c.x; center_[1] = c.y; center_[2] = c.z;
    radius_ = std::max(glm::length(0.5f * (bmax - bmin)), 1e-3f);

    // Build the scene graph starting from the default scene's roots.
    float identity[16];
    mat4_identity(identity);
    if (!asset.scenes.empty()) {
        const size_t si = static_cast<size_t>(std::clamp(asset.default_scene, 0,
                                                         static_cast<int32_t>(asset.scenes.size()) - 1));
        for (int32_t root : asset.scenes[si].root_nodes) collect_nodes(asset, root, identity);
    }
    // Fallback when a file has meshes but no scene graph.
    if (prims_.empty()) {
        for (size_t mi = 0; mi < asset.meshes.size(); ++mi)
            for (const auto& prim : asset.meshes[mi].primitives) {
                float color[4] = {0.8f, 0.8f, 0.8f, 1.0f};
                upload_primitive(asset, prim, identity, color);
            }
    }
    return !prims_.empty();
}

void GlbViewer::draw(int drawable_w, int drawable_h, float time_seconds) {
    if (prims_.empty() || program_ == 0) return;
    glEnable(GL_DEPTH_TEST);
    glViewport(0, 0, drawable_w, drawable_h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(program_);

    const float aspect = drawable_h > 0 ? static_cast<float>(drawable_w) / static_cast<float>(drawable_h) : 1.0f;
    const float fovy = glm::radians(45.0f);
    const glm::vec3 center(center_[0], center_[1], center_[2]);
    const float dist = radius_ / std::sin(fovy * 0.5f) * 1.25f;
    const float yaw = time_seconds * 0.6f;
    const glm::vec3 eye = center + glm::vec3(std::sin(yaw) * dist, radius_ * 0.6f, std::cos(yaw) * dist);
    const glm::mat4 view = glm::lookAt(eye, center, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 proj = glm::perspective(fovy, aspect, radius_ * 0.01f, radius_ * 50.0f);
    const glm::mat4 vp = proj * view;
    const glm::vec3 light(0.4f, 1.0f, 0.6f);
    glUniform3f(loc_light_, light.x, light.y, light.z);

    for (const GpuPrimitive& p : prims_) {
        glm::mat4 model = glm::make_mat4(p.model);
        glm::mat4 mvp = vp * model;
        glUniformMatrix4fv(loc_mvp_, 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(loc_model_, 1, GL_FALSE, glm::value_ptr(model));
        glUniform4fv(loc_color_, 1, p.color);

        glBindBuffer(GL_ARRAY_BUFFER, p.vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, p.ibo);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(0));
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
        glDrawElements(GL_TRIANGLES, p.index_count, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(0));
    }
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDisable(GL_DEPTH_TEST);
}

} // namespace aicha::viewer
