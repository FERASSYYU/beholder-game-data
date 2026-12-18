#include "aicha/glb/glb_vfs.hpp"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace aicha::glb {

namespace {

bool is_safe_relative_uri(const std::string& uri) {
    if (uri.empty()) {
        return false;
    }
    if (uri.find("://") != std::string::npos) {
        return false;
    }
    if (uri.front() == '/' || uri.front() == '\\') {
        return false;
    }
    if (uri.size() >= 2 && uri[1] == ':') {
        return false;
    }

    fs::path p(uri);
    for (const auto& part : p) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

bool is_within_root(const fs::path& root, const fs::path& candidate) {
    std::error_code ec;
    const fs::path norm_root = fs::weakly_canonical(root, ec);
    if (ec) {
        return false;
    }
    const fs::path norm_cand = fs::weakly_canonical(candidate, ec);
    if (ec) {
        return false;
    }

    auto root_it = norm_root.begin();
    auto cand_it = norm_cand.begin();
    for (; root_it != norm_root.end(); ++root_it, ++cand_it) {
        if (cand_it == norm_cand.end() || *root_it != *cand_it) {
            return false;
        }
    }
    return true;
}

ModelLoadError read_file_bounded(const fs::path& path, size_t max_bytes, std::vector<uint8_t>& out) {
    std::error_code ec;
    if (!fs::exists(path, ec) || ec) {
        return {LoadErrorCode::FileNotFound, LoadStage::FileRead, "Asset file not found: " + path.string(), {}};
    }
    if (!fs::is_regular_file(path, ec) || ec) {
        return {LoadErrorCode::IoFailure, LoadStage::FileRead, "Not a regular file: " + path.string(), {}};
    }
    const auto file_size = fs::file_size(path, ec);
    if (ec) {
        return {LoadErrorCode::IoFailure, LoadStage::FileRead, "Failed to query file size", {}};
    }
    if (file_size > max_bytes) {
        return {LoadErrorCode::FileTooLarge, LoadStage::FileRead, "File exceeds configured max_file_bytes", {}};
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return {LoadErrorCode::IoFailure, LoadStage::FileRead, "Unable to open file for reading", {}};
    }

    out.resize(static_cast<size_t>(file_size));
    if (file_size > 0) {
        ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(file_size));
        if (!ifs) {
            out.clear();
            return {LoadErrorCode::TruncatedData, LoadStage::FileRead, "Short read while reading file", {}};
        }
    }
    return {};
}

} // namespace

SandboxedFileVfs::SandboxedFileVfs(std::string root_directory)
    : root_directory_(std::move(root_directory)) {}

ModelLoadError SandboxedFileVfs::read_file(
    const std::string& relative_or_root_path,
    size_t max_bytes,
    std::vector<uint8_t>& out_bytes) const {
    if (root_directory_.empty()) {
        return {LoadErrorCode::InvalidArguments, LoadStage::InputValidation, "Root directory is empty", {}};
    }
    if (!is_safe_relative_uri(relative_or_root_path)) {
        return {LoadErrorCode::PathTraversalDenied, LoadStage::InputValidation, "Unsafe asset path: " + relative_or_root_path, {}};
    }

    const fs::path root(root_directory_);
    const fs::path target = root / fs::path(relative_or_root_path);
    if (!is_within_root(root, target)) {
        return {LoadErrorCode::PathTraversalDenied, LoadStage::InputValidation, "Path escapes VFS root", {}};
    }
    return read_file_bounded(target, max_bytes, out_bytes);
}

ModelLoadError SandboxedFileVfs::resolve_relative(
    const std::string& base_asset_path,
    const std::string& uri,
    size_t max_bytes,
    std::vector<uint8_t>& out_bytes) const {
    if (!is_safe_relative_uri(uri)) {
        return {LoadErrorCode::PathTraversalDenied, LoadStage::FileRead, "URI escapes asset sandbox: " + uri, {}};
    }

    const fs::path root(root_directory_);
    const fs::path base_dir = fs::path(base_asset_path).parent_path();
    const fs::path candidate = root / base_dir / fs::path(uri);
    if (!is_within_root(root, candidate)) {
        return {LoadErrorCode::PathTraversalDenied, LoadStage::FileRead, "Resolved URI escapes VFS root", {}};
    }
    return read_file_bounded(candidate, max_bytes, out_bytes);
}

} // namespace aicha::glb
