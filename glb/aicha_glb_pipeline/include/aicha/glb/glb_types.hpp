#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "aicha/glb/glb_error.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aicha::glb {

enum class AlphaMode : uint8_t {
    Opaque = 0,
    Mask,
    Blend
};

enum class PrimitiveTopology : uint8_t {
    Points = 0,
    Lines,
    LineLoop,
    LineStrip,
    Triangles,
    TriangleStrip,
    TriangleFan
};

enum class TextureWrapMode : uint16_t {
    ClampToEdge = 33071,
    MirroredRepeat = 33648,
    Repeat = 10497
};

enum class TextureFilterMode : uint16_t {
    Nearest = 9728,
    Linear = 9729,
    NearestMipmapNearest = 9984,
    LinearMipmapNearest = 9985,
    NearestMipmapLinear = 9986,
    LinearMipmapLinear = 9987
};

struct Vertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 texcoord0{0.0f};
    glm::vec4 tangent{0.0f, 0.0f, 0.0f, 1.0f};
    bool has_normal{false};
    bool has_texcoord0{false};
    bool has_tangent{false};
};

struct Sampler {
    TextureFilterMode min_filter{TextureFilterMode::LinearMipmapLinear};
    TextureFilterMode mag_filter{TextureFilterMode::Linear};
    TextureWrapMode wrap_s{TextureWrapMode::Repeat};
    TextureWrapMode wrap_t{TextureWrapMode::Repeat};
};

struct ImageAsset {
    std::string name;
    std::string uri;
    int32_t width{0};
    int32_t height{0};
    int32_t channels{0};
    bool is_embedded{false};
    bool decoded{false};
    std::vector<uint8_t> rgba_pixels;
};

struct Texture {
    std::string name;
    int32_t image_index{-1};
    int32_t sampler_index{-1};
};

struct Material {
    std::string name;
    glm::vec4 base_color_factor{1.0f};
    int32_t base_color_texture{-1};
    uint32_t base_color_texcoord{0};

    float metallic_factor{1.0f};
    float roughness_factor{1.0f};
    int32_t metallic_roughness_texture{-1};
    uint32_t metallic_roughness_texcoord{0};

    int32_t normal_texture{-1};
    float normal_scale{1.0f};
    int32_t occlusion_texture{-1};
    float occlusion_strength{1.0f};
    int32_t emissive_texture{-1};
    glm::vec3 emissive_factor{0.0f};

    AlphaMode alpha_mode{AlphaMode::Opaque};
    float alpha_cutoff{0.5f};
    bool double_sided{false};
    bool unlit_hint{false};
};

struct MorphTarget {
    std::string name;
    std::vector<glm::vec3> position_deltas;
    std::vector<glm::vec3> normal_deltas;
    std::vector<glm::vec3> tangent_deltas;
};

struct MeshPrimitive {
    PrimitiveTopology topology{PrimitiveTopology::Triangles};
    int32_t material_index{-1};

    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices_u32;
    bool has_32bit_indices{false};

    std::vector<MorphTarget> morph_targets;
    glm::vec3 bounds_min{0.0f};
    glm::vec3 bounds_max{0.0f};
};

struct ModelMesh {
    std::string name;
    std::vector<MeshPrimitive> primitives;
    std::vector<float> morph_weights;
};

struct ModelNode {
    std::string name;
    int32_t parent_index{-1};
    std::vector<int32_t> children;
    int32_t mesh_index{-1};
    int32_t skin_index{-1};

    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    bool has_matrix{false};
    glm::mat4 local_matrix{1.0f};
    glm::mat4 world_matrix{1.0f};
};

struct ModelScene {
    std::string name;
    std::vector<int32_t> root_nodes;
};

struct ModelSkin {
    std::string name;
    int32_t skeleton_root_node{-1};
    std::vector<int32_t> joint_nodes;
    std::vector<glm::mat4> inverse_bind_matrices;
};

enum class AnimationPath : uint8_t {
    Translation = 0,
    Rotation,
    Scale,
    Weights,
    Unknown
};

enum class AnimationInterpolation : uint8_t {
    Linear = 0,
    Step,
    CubicSpline
};

struct AnimationChannel {
    int32_t target_node{-1};
    AnimationPath path{AnimationPath::Unknown};
    AnimationInterpolation interpolation{AnimationInterpolation::Linear};
    std::vector<float> timestamps;
    std::vector<glm::vec4> values;
};

struct AnimationClip {
    std::string name;
    float duration_seconds{0.0f};
    std::vector<AnimationChannel> channels;
};

struct ModelBounds {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    bool valid{false};
};

struct ModelMetadata {
    std::string generator;
    std::string version;
    std::string source_name;
    std::vector<std::string> extensions_used;
    std::vector<std::string> extensions_required;
    std::vector<std::string> unsupported_required_extensions;
    std::vector<std::string> warnings;
    std::vector<std::string> deferred_features;
    size_t source_bytes{0};
    bool has_sparse_accessors{false};
    bool has_skins{false};
    bool has_animations{false};
    bool has_morph_targets{false};
};

struct ModelAsset {
    ModelMetadata metadata;
    ModelBounds bounds;
    int32_t default_scene{0};

    std::vector<ModelScene> scenes;
    std::vector<ModelNode> nodes;
    std::vector<ModelMesh> meshes;
    std::vector<Material> materials;
    std::vector<Texture> textures;
    std::vector<ImageAsset> images;
    std::vector<Sampler> samplers;
    std::vector<ModelSkin> skins;
    std::vector<AnimationClip> animations;

    void clear() noexcept;
};

struct ModelLoadResult {
    ModelAsset asset;
    ModelLoadError error;

    [[nodiscard]] bool ok() const noexcept { return error.ok(); }
};

} // namespace aicha::glb
