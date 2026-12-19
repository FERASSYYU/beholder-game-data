#include "cabin_renderer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <glm/gtc/matrix_access.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace aicha::cabin {

namespace {

constexpr const char* kSceneVs =
    "attribute vec3 a_pos;\n"
    "attribute vec3 a_nrm;\n"
    "attribute vec2 a_uv;\n"
    "uniform mat4 u_mvp;\n"
    "uniform mat4 u_model;\n"
    "varying vec3 v_nrm;\n"
    "varying vec2 v_uv;\n"
    "varying float v_dist;\n"
    "uniform vec3 u_eye;\n"
    "void main() {\n"
    "  vec4 wp = u_model * vec4(a_pos, 1.0);\n"
    "  gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
    "  v_nrm = mat3(u_model) * a_nrm;\n"
    "  v_uv = a_uv;\n"
    "  v_dist = length(wp.xyz - u_eye);\n"
    "}\n";

constexpr const char* kSceneFs =
    "precision mediump float;\n"
    "varying vec3 v_nrm;\n"
    "varying vec2 v_uv;\n"
    "varying float v_dist;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec4 u_color;\n"
    "uniform vec3 u_sun;\n"
    "uniform vec3 u_sun_col;\n"
    "uniform vec3 u_sky_amb;\n"
    "uniform vec3 u_gnd_amb;\n"
    "uniform vec3 u_fog;\n"
    "uniform float u_fog_density;\n"
    "uniform float u_cutoff;\n"
    "uniform float u_use_cutoff;\n"
    "void main() {\n"
    "  vec4 base = u_color * texture2D(u_tex, v_uv);\n"
    "  if (u_use_cutoff > 0.5 && base.a < u_cutoff) discard;\n"
    "  vec3 n = normalize(v_nrm);\n"
    "  if (!gl_FrontFacing) n = -n;\n"
    "  float d = max(dot(n, u_sun), 0.0);\n"
    "  float hemi = 0.5 + 0.5 * n.y;\n"
    "  vec3 amb = mix(u_gnd_amb, u_sky_amb, hemi);\n"
    "  vec3 lit = base.rgb * (amb + d * u_sun_col);\n"
    "  float f = 1.0 - exp(-u_fog_density * u_fog_density * v_dist * v_dist);\n"
    "  gl_FragColor = vec4(mix(lit, u_fog, f), base.a);\n"
    "}\n";

constexpr const char* kSkyVs =
    "attribute vec2 a_pos;\n"
    "varying vec2 v_ndc;\n"
    "void main() {\n"
    "  v_ndc = a_pos;\n"
    "  gl_Position = vec4(a_pos, 0.9999, 1.0);\n"
    "}\n";

constexpr const char* kSkyFs =
    "precision mediump float;\n"
    "varying vec2 v_ndc;\n"
    "uniform vec3 u_top;\n"
    "uniform vec3 u_horizon;\n"
    "void main() {\n"
    "  float t = clamp(v_ndc.y * 0.5 + 0.5, 0.0, 1.0);\n"
    "  float k = smoothstep(0.42, 0.95, t);\n"
    "  gl_FragColor = vec4(mix(u_horizon, u_top, k), 1.0);\n"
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
        std::printf("cabin: shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint link_program(const char* vs_src, const char* fs_src, const char* const* attribs, int attrib_count) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    for (int i = 0; i < attrib_count; ++i) glBindAttribLocation(p, static_cast<GLuint>(i), attribs[i]);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        std::printf("cabin: program link failed\n");
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

bool is_pow2(int v) { return v > 0 && (v & (v - 1)) == 0; }

} // namespace

CabinRenderer::~CabinRenderer() { release(); }

bool CabinRenderer::init() {
    if (ready()) return true;   // idempotent: never create a second set of programs
    return build_programs();
}

bool CabinRenderer::gl_objects_valid() const {
    if (!ready() || glIsProgram(program_) != GL_TRUE || glIsProgram(sky_program_) != GL_TRUE) return false;
    if (!geometry_.empty() && glIsBuffer(geometry_.front().vbo) != GL_TRUE) return false;
    if (!textures_.empty() && glIsTexture(textures_.front()) != GL_TRUE) return false;
    return true;
}

bool CabinRenderer::build_programs() {
    const char* scene_attribs[] = {"a_pos", "a_nrm", "a_uv"};
    program_ = link_program(kSceneVs, kSceneFs, scene_attribs, 3);
    const char* sky_attribs[] = {"a_pos"};
    sky_program_ = link_program(kSkyVs, kSkyFs, sky_attribs, 1);
    if (!program_ || !sky_program_) return false;

    loc_mvp_ = glGetUniformLocation(program_, "u_mvp");
    loc_model_ = glGetUniformLocation(program_, "u_model");
    loc_color_ = glGetUniformLocation(program_, "u_color");
    loc_tex_ = glGetUniformLocation(program_, "u_tex");
    loc_eye_ = glGetUniformLocation(program_, "u_eye");
    loc_sun_ = glGetUniformLocation(program_, "u_sun");
    loc_sun_col_ = glGetUniformLocation(program_, "u_sun_col");
    loc_sky_amb_ = glGetUniformLocation(program_, "u_sky_amb");
    loc_gnd_amb_ = glGetUniformLocation(program_, "u_gnd_amb");
    loc_fog_ = glGetUniformLocation(program_, "u_fog");
    loc_fog_density_ = glGetUniformLocation(program_, "u_fog_density");
    loc_cutoff_ = glGetUniformLocation(program_, "u_cutoff");
    loc_use_cutoff_ = glGetUniformLocation(program_, "u_use_cutoff");
    loc_sky_top_ = glGetUniformLocation(sky_program_, "u_top");
    loc_sky_hor_ = glGetUniformLocation(sky_program_, "u_horizon");

    if (!sky_vbo_) {
        const float quad[] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
        glGenBuffers(1, &sky_vbo_);
        glBindBuffer(GL_ARRAY_BUFFER, sky_vbo_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    if (!white_texture_) {
        const unsigned char white[4] = {255, 255, 255, 255};
        glGenTextures(1, &white_texture_);
        glBindTexture(GL_TEXTURE_2D, white_texture_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return true;
}

GLuint CabinRenderer::make_texture(const aicha::glb::ImageAsset& img, bool repeat) {
    const bool pow2 = is_pow2(img.width) && is_pow2(img.height);
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba_pixels.data());
    // NPOT textures in GLES 2.0 must clamp and cannot use mipmaps.
    const bool use_repeat = repeat && pow2;
    if (pow2) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        stats_.texture_bytes += static_cast<size_t>(img.width) * img.height * 4 * 4 / 3;
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        stats_.texture_bytes += static_cast<size_t>(img.width) * img.height * 4;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    const GLint wrap = use_repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return tex;
}

int CabinRenderer::build_geometry(const aicha::glb::MeshPrimitive& prim) {
    if (prim.topology != aicha::glb::PrimitiveTopology::Triangles || prim.vertices.empty() ||
        prim.vertices.size() > 65536) {
        return -1;
    }
    std::vector<float> inter;
    inter.reserve(prim.vertices.size() * 8);
    glm::vec3 lmin(1e30f), lmax(-1e30f);
    for (const aicha::glb::Vertex& v : prim.vertices) {
        inter.push_back(v.position.x); inter.push_back(v.position.y); inter.push_back(v.position.z);
        const glm::vec3 n = v.has_normal ? v.normal : glm::vec3(0.0f, 1.0f, 0.0f);
        inter.push_back(n.x); inter.push_back(n.y); inter.push_back(n.z);
        const glm::vec2 uv = v.has_texcoord0 ? v.texcoord0 : glm::vec2(0.0f);
        inter.push_back(uv.x); inter.push_back(uv.y);
        lmin = glm::min(lmin, v.position);
        lmax = glm::max(lmax, v.position);
    }
    std::vector<uint16_t> idx;
    if (!prim.indices_u32.empty()) {
        idx.reserve(prim.indices_u32.size());
        for (uint32_t i : prim.indices_u32) {
            if (i >= prim.vertices.size()) return -1;
            idx.push_back(static_cast<uint16_t>(i));
        }
    } else {
        for (size_t i = 0; i < prim.vertices.size(); ++i) idx.push_back(static_cast<uint16_t>(i));
    }
    if (idx.size() < 3) return -1;

    Geometry g;
    g.index_count = static_cast<GLsizei>(idx.size());
    g.lmin = lmin;
    g.lmax = lmax;
    glGenBuffers(1, &g.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(inter.size() * sizeof(float)), inter.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &g.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    stats_.vertex_index_bytes += inter.size() * sizeof(float) + idx.size() * sizeof(uint16_t);
    stats_.vertices += prim.vertices.size();
    stats_.triangles += idx.size() / 3;
    geometry_.push_back(g);
    return static_cast<int>(geometry_.size() - 1);
}

bool CabinRenderer::upload(aicha::glb::ModelAsset& asset, const std::vector<FlatPrimitive>& flat) {
    release();
    if (!ready() && !build_programs()) return false;

    // Textures: one GL texture per glTF texture that is a base color texture of some primitive.
    texture_slot_.assign(asset.textures.size(), -1);
    for (size_t ti = 0; ti < asset.textures.size(); ++ti) {
        const int32_t img_index = asset.textures[ti].image_index;
        if (img_index < 0 || static_cast<size_t>(img_index) >= asset.images.size()) continue;
        aicha::glb::ImageAsset& img = asset.images[static_cast<size_t>(img_index)];
        if (img.rgba_pixels.size() < static_cast<size_t>(img.width) * img.height * 4 || img.width <= 0) continue;
        bool repeat = true;
        if (asset.textures[ti].sampler_index >= 0 &&
            static_cast<size_t>(asset.textures[ti].sampler_index) < asset.samplers.size()) {
            const auto& s = asset.samplers[static_cast<size_t>(asset.textures[ti].sampler_index)];
            repeat = s.wrap_s == aicha::glb::TextureWrapMode::Repeat && s.wrap_t == aicha::glb::TextureWrapMode::Repeat;
        }
        texture_slot_[ti] = static_cast<int>(textures_.size());
        textures_.push_back(make_texture(img, repeat));
        // CPU copy is no longer needed once the texture is on the GPU.
        std::vector<uint8_t>().swap(img.rgba_pixels);
    }
    stats_.textures = textures_.size();

    // Geometry: one buffer per unique source primitive, shared by every node that uses it.
    // unique_src[k] maps to unique_geo[k] (a geometry index, or -1 when the primitive is skipped).
    std::vector<const aicha::glb::MeshPrimitive*> unique_src;
    std::vector<int> unique_geo;
    for (const FlatPrimitive& fp : flat) {
        bool seen = false;
        for (const aicha::glb::MeshPrimitive* u : unique_src) if (u == fp.prim) { seen = true; break; }
        if (seen) continue;
        unique_src.push_back(fp.prim);
        unique_geo.push_back(build_geometry(*fp.prim));
    }
    stats_.unique_primitives = geometry_.size();


    // Draw items: one per flattened node primitive.
    items_.clear();
    for (const FlatPrimitive& fp : flat) {
        int geo = -1;
        for (size_t k = 0; k < unique_src.size(); ++k)
            if (unique_src[k] == fp.prim) { geo = unique_geo[k]; break; }
        if (geo < 0) continue;
        DrawItem it;
        it.geometry = geo;
        it.world = fp.local;
        it.color = glm::vec4(fp.color[0], fp.color[1], fp.color[2], fp.color[3]);
        it.texture = white_texture_;
        if (fp.base_texture >= 0 && static_cast<size_t>(fp.base_texture) < texture_slot_.size() &&
            texture_slot_[static_cast<size_t>(fp.base_texture)] >= 0) {
            it.texture = textures_[static_cast<size_t>(texture_slot_[static_cast<size_t>(fp.base_texture)])];
        }
        it.alpha_mode = fp.alpha_mode;
        it.alpha_cutoff = fp.alpha_cutoff;
        it.double_sided = fp.double_sided;
        // World AABB from the 8 transformed corners of the local bounds.
        const Geometry& g = geometry_[static_cast<size_t>(geo)];
        glm::vec3 wmin(1e30f), wmax(-1e30f);
        for (int c = 0; c < 8; ++c) {
            const glm::vec3 corner((c & 1) ? g.lmax.x : g.lmin.x, (c & 2) ? g.lmax.y : g.lmin.y,
                                   (c & 4) ? g.lmax.z : g.lmin.z);
            const glm::vec3 w = glm::vec3(it.world * glm::vec4(corner, 1.0f));
            wmin = glm::min(wmin, w);
            wmax = glm::max(wmax, w);
        }
        it.wmin = wmin;
        it.wmax = wmax;
        it.center = 0.5f * (wmin + wmax);
        items_.push_back(it);
    }
    stats_.draw_items = items_.size();

    opaque_order_.clear();
    blend_order_.clear();
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].alpha_mode == 2) blend_order_.push_back(i);
        else opaque_order_.push_back(i);
    }
    // Opaque draws grouped by texture, so texture binds are rare.
    std::sort(opaque_order_.begin(), opaque_order_.end(),
              [&](size_t a, size_t b) { return items_[a].texture < items_[b].texture; });
    stats_.blended_draws = blend_order_.size();
    return true;
}

void CabinRenderer::release() {
    for (Geometry& g : geometry_) {
        if (g.vbo) glDeleteBuffers(1, &g.vbo);
        if (g.ibo) glDeleteBuffers(1, &g.ibo);
    }
    geometry_.clear();
    for (GLuint t : textures_) if (t) glDeleteTextures(1, &t);
    textures_.clear();
    texture_slot_.clear();
    items_.clear();
    opaque_order_.clear();
    blend_order_.clear();
    stats_ = RenderStats{};
}

void CabinRenderer::forget_gl_handles() {
    geometry_.clear();
    textures_.clear();
    texture_slot_.clear();
    items_.clear();
    opaque_order_.clear();
    blend_order_.clear();
    white_texture_ = 0;
    program_ = sky_program_ = sky_vbo_ = 0;
    stats_ = RenderStats{};
}

void CabinRenderer::extract_planes(const glm::mat4& vp) {
    // Gribb and Hartmann plane extraction from rows of the view-projection matrix.
    for (int i = 0; i < 3; ++i) {
        const glm::vec4 row_w = glm::row(vp, 3);
        const glm::vec4 row_i = glm::row(vp, i);
        planes_[2 * i] = row_w + row_i;       // left/bottom/near
        planes_[2 * i + 1] = row_w - row_i;   // right/top/far
    }
    for (glm::vec4& p : planes_) {
        const float len = glm::length(glm::vec3(p));
        if (len > 1e-9f) p /= len;
    }
}

bool CabinRenderer::frustum_visible(const glm::vec3& mn, const glm::vec3& mx) const {
    for (const glm::vec4& p : planes_) {
        // Positive vertex of the box along the plane normal.
        const glm::vec3 pv(p.x >= 0 ? mx.x : mn.x, p.y >= 0 ? mx.y : mn.y, p.z >= 0 ? mx.z : mn.z);
        if (glm::dot(glm::vec3(p), pv) + p.w < 0.0f) return false;
    }
    return true;
}

void CabinRenderer::draw(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye,
                         int drawable_w, int drawable_h, const Lighting& light, float max_distance) {
    if (!ready() || drawable_w <= 0 || drawable_h <= 0) return;
    const glm::mat4 vp = proj * view;
    extract_planes(vp);

    glViewport(0, 0, drawable_w, drawable_h);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glUseProgram(sky_program_);
    glBindBuffer(GL_ARRAY_BUFFER, sky_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void*>(0));
    glUniform3f(loc_sky_top_, light.sky_top.x, light.sky_top.y, light.sky_top.z);
    glUniform3f(loc_sky_hor_, light.fog_color.x, light.fog_color.y, light.fog_color.z);
    glClearColor(light.fog_color.x, light.fog_color.y, light.fog_color.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glUseProgram(program_);
    glUniform3f(loc_sun_, light.sun_dir.x, light.sun_dir.y, light.sun_dir.z);
    glUniform3f(loc_sun_col_, light.sun_color.x, light.sun_color.y, light.sun_color.z);
    glUniform3f(loc_sky_amb_, light.sky_ambient.x, light.sky_ambient.y, light.sky_ambient.z);
    glUniform3f(loc_gnd_amb_, light.ground_ambient.x, light.ground_ambient.y, light.ground_ambient.z);
    glUniform3f(loc_fog_, light.fog_color.x, light.fog_color.y, light.fog_color.z);
    glUniform1f(loc_fog_density_, light.fog_density);
    glUniform3f(loc_eye_, eye.x, eye.y, eye.z);
    glUniform1i(loc_tex_, 0);
    glActiveTexture(GL_TEXTURE0);

    stats_.draw_calls = 0;
    stats_.triangles_per_frame = 0;
    stats_.culled = 0;
    GLuint bound_tex = 0;
    bool bound_cull = false;
    bool cull_state_known = false;
    bool cutoff_on = false;
    bool blend_on = false;

    auto draw_item = [&](const DrawItem& it) {
        const Geometry& g = geometry_[static_cast<size_t>(it.geometry)];
        const glm::mat4 mvp = vp * it.world;
        glUniformMatrix4fv(loc_mvp_, 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(loc_model_, 1, GL_FALSE, glm::value_ptr(it.world));
        glUniform4fv(loc_color_, 1, glm::value_ptr(it.color));
        if (it.texture != bound_tex) {
            glBindTexture(GL_TEXTURE_2D, it.texture);
            bound_tex = it.texture;
        }
        const bool want_cutoff = it.alpha_mode == 1;
        if (want_cutoff != cutoff_on) {
            glUniform1f(loc_use_cutoff_, want_cutoff ? 1.0f : 0.0f);
            cutoff_on = want_cutoff;
        }
        glUniform1f(loc_cutoff_, it.alpha_cutoff);
        const bool want_blend = it.alpha_mode == 2;
        if (want_blend != blend_on) {
            if (want_blend) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
            else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
            blend_on = want_blend;
        }
        const bool want_cull = !it.double_sided;
        if (!cull_state_known || want_cull != bound_cull) {
            if (want_cull) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            else glDisable(GL_CULL_FACE);
            bound_cull = want_cull;
            cull_state_known = true;
        }
        glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(0));
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
        glDrawElements(GL_TRIANGLES, g.index_count, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(0));
        stats_.draw_calls++;
        stats_.triangles_per_frame += static_cast<size_t>(g.index_count) / 3;
    };

    auto visible = [&](const DrawItem& it) {
        if (glm::distance(it.center, eye) > max_distance || !frustum_visible(it.wmin, it.wmax)) {
            stats_.culled++;
            return false;
        }
        return true;
    };

    for (size_t i : opaque_order_) if (visible(items_[i])) draw_item(items_[i]);

    // Blended surfaces: far to near, depth written off.
    std::vector<size_t> blends;
    for (size_t i : blend_order_) if (visible(items_[i])) blends.push_back(i);
    std::sort(blends.begin(), blends.end(),
              [&](size_t a, size_t b) { return glm::distance(items_[a].center, eye) > glm::distance(items_[b].center, eye); });
    for (size_t i : blends) draw_item(items_[i]);

    if (blend_on) { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
}

} // namespace aicha::cabin
