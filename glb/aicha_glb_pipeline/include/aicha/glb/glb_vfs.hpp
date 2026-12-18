#pragma once

#include "aicha/glb/glb_error.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aicha::glb {

class IVfsSource {
public:
    virtual ~IVfsSource() = default;

    virtual ModelLoadError read_file(
        const std::string& relative_or_root_path,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const = 0;

    virtual ModelLoadError resolve_relative(
        const std::string& base_asset_path,
        const std::string& uri,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const = 0;
};

class SandboxedFileVfs final : public IVfsSource {
public:
    explicit SandboxedFileVfs(std::string root_directory);

    ModelLoadError read_file(
        const std::string& relative_or_root_path,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const override;

    ModelLoadError resolve_relative(
        const std::string& base_asset_path,
        const std::string& uri,
        size_t max_bytes,
        std::vector<uint8_t>& out_bytes) const override;

private:
    std::string root_directory_;
};

} // namespace aicha::glb
