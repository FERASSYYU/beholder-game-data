#pragma once

#include "aicha/glb/glb_limits.hpp"
#include "aicha/glb/glb_types.hpp"
#include "aicha/glb/glb_vfs.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace aicha::glb {

class GlbAssetLoader {
public:
    explicit GlbAssetLoader(ModelLimits limits = {});

    [[nodiscard]] const ModelLimits& limits() const noexcept { return limits_; }

    ModelLoadResult load_from_memory(
        const uint8_t* data,
        size_t size,
        const std::string& source_name = "memory.glb",
        const IVfsSource* vfs = nullptr,
        const std::string& base_asset_path = {}) const;

    ModelLoadResult load_from_vfs(
        const IVfsSource& vfs,
        const std::string& asset_path) const;

    ModelLoadResult load_from_file(const std::string& file_path) const;

private:
    ModelLimits limits_;
};

} // namespace aicha::glb
