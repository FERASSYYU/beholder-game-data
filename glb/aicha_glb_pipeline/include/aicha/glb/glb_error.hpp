#pragma once

#include <cstdint>
#include <string>

namespace aicha::glb {

enum class LoadStage : uint8_t {
    None = 0,
    InputValidation,
    FileRead,
    GlbParse,
    Validation,
    ExtensionsAudit,
    BuffersAndAccessors,
    GeometryExtraction,
    SceneGraph,
    MaterialsAndTextures,
    SkinsAndAnimations,
    BoundsCalculation,
    Gles2Plan
};

enum class LoadErrorCode : uint8_t {
    Ok = 0,
    InvalidArguments,
    PathTraversalDenied,
    FileNotFound,
    FileTooLarge,
    IoFailure,
    InvalidHeader,
    InvalidChunk,
    TruncatedData,
    ValidationFailed,
    UnsupportedRequiredExtension,
    BufferOutOfBounds,
    InvalidAccessor,
    InvalidIndices,
    InvalidNodeReference,
    MissingResource,
    ImageDecodeFailed,
    ImageTooLarge,
    ResourceLimitExceeded,
    InternalError
};

struct ModelLoadError {
    LoadErrorCode code{LoadErrorCode::Ok};
    LoadStage stage{LoadStage::None};
    std::string detail;
    std::string extension_name;

    [[nodiscard]] bool ok() const noexcept { return code == LoadErrorCode::Ok; }
    [[nodiscard]] std::string format() const;
};

const char* to_string(LoadStage stage) noexcept;
const char* to_string(LoadErrorCode code) noexcept;

} // namespace aicha::glb
