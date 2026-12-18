#include "aicha/glb/glb_error.hpp"

namespace aicha::glb {

const char* to_string(LoadStage stage) noexcept {
    switch (stage) {
        case LoadStage::None: return "None";
        case LoadStage::InputValidation: return "InputValidation";
        case LoadStage::FileRead: return "FileRead";
        case LoadStage::GlbParse: return "GlbParse";
        case LoadStage::Validation: return "Validation";
        case LoadStage::ExtensionsAudit: return "ExtensionsAudit";
        case LoadStage::BuffersAndAccessors: return "BuffersAndAccessors";
        case LoadStage::GeometryExtraction: return "GeometryExtraction";
        case LoadStage::SceneGraph: return "SceneGraph";
        case LoadStage::MaterialsAndTextures: return "MaterialsAndTextures";
        case LoadStage::SkinsAndAnimations: return "SkinsAndAnimations";
        case LoadStage::BoundsCalculation: return "BoundsCalculation";
        case LoadStage::Gles2Plan: return "Gles2Plan";
    }
    return "Unknown";
}

const char* to_string(LoadErrorCode code) noexcept {
    switch (code) {
        case LoadErrorCode::Ok: return "Ok";
        case LoadErrorCode::InvalidArguments: return "InvalidArguments";
        case LoadErrorCode::PathTraversalDenied: return "PathTraversalDenied";
        case LoadErrorCode::FileNotFound: return "FileNotFound";
        case LoadErrorCode::FileTooLarge: return "FileTooLarge";
        case LoadErrorCode::IoFailure: return "IoFailure";
        case LoadErrorCode::InvalidHeader: return "InvalidHeader";
        case LoadErrorCode::InvalidChunk: return "InvalidChunk";
        case LoadErrorCode::TruncatedData: return "TruncatedData";
        case LoadErrorCode::ValidationFailed: return "ValidationFailed";
        case LoadErrorCode::UnsupportedRequiredExtension: return "UnsupportedRequiredExtension";
        case LoadErrorCode::BufferOutOfBounds: return "BufferOutOfBounds";
        case LoadErrorCode::InvalidAccessor: return "InvalidAccessor";
        case LoadErrorCode::InvalidIndices: return "InvalidIndices";
        case LoadErrorCode::InvalidNodeReference: return "InvalidNodeReference";
        case LoadErrorCode::MissingResource: return "MissingResource";
        case LoadErrorCode::ImageDecodeFailed: return "ImageDecodeFailed";
        case LoadErrorCode::ImageTooLarge: return "ImageTooLarge";
        case LoadErrorCode::ResourceLimitExceeded: return "ResourceLimitExceeded";
        case LoadErrorCode::InternalError: return "InternalError";
    }
    return "Unknown";
}

std::string ModelLoadError::format() const {
    std::string out = "[";
    out += to_string(stage);
    out += "] ";
    out += to_string(code);
    if (!extension_name.empty()) {
        out += " (ext=";
        out += extension_name;
        out += ")";
    }
    if (!detail.empty()) {
        out += ": ";
        out += detail;
    }
    return out;
}

} // namespace aicha::glb
