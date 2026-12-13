#include "ichnos/svg/svg_io.hpp"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace ichnos::svg {

namespace {

std::atomic<std::uint64_t> g_temp_counter{0};

}  // namespace

core::Expected<std::filesystem::path> resolve_safe_path(const std::filesystem::path& base_dir,
                                                        const std::filesystem::path& user_path) {
    if (user_path.empty()) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidArgument, "Empty file path"});
    }
    if (user_path.is_absolute()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::SecurityViolation, "Absolute path not allowed"});
    }
    for (const auto& part : user_path) {
        if (part == "..") {
            return core::Unexpected(core::Error{core::ErrorCode::SecurityViolation,
                                                "Path traversal ('..') is forbidden"});
        }
    }

    std::error_code ec;
    const std::filesystem::path canon_base = std::filesystem::weakly_canonical(base_dir, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to resolve base directory"});
    }
    const std::filesystem::path candidate =
        std::filesystem::weakly_canonical(canon_base / user_path, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to resolve target path"});
    }

    auto base_it = canon_base.begin();
    auto cand_it = candidate.begin();
    for (; base_it != canon_base.end(); ++base_it, ++cand_it) {
        if (cand_it == candidate.end() || *base_it != *cand_it) {
            return core::Unexpected(core::Error{core::ErrorCode::SecurityViolation,
                                                "Resolved path escapes base directory"});
        }
    }

    return candidate;
}

core::Expected<void> write_file_atomic(const std::filesystem::path& path,
                                       std::string_view content) {
    if (path.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Target path is empty"});
    }

    std::error_code ec;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Cannot create parent directory"});
        }
    }

    const std::uint64_t seq = g_temp_counter.fetch_add(1, std::memory_order_relaxed);
    std::filesystem::path temp_path = path;
    temp_path += ".tmp." + std::to_string(seq);

    {
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Failed to open temporary file for writing"});
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(temp_path, ec);
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Failed writing to temporary file"});
        }
    }

    std::filesystem::rename(temp_path, path, ec);
    if (ec) {
        std::filesystem::remove(temp_path, ec);
        return core::Unexpected(core::Error{core::ErrorCode::IoError,
                                            "Failed to atomically rename temporary file"});
    }

    return {};
}

core::Expected<SvgParseResult> load_svg_file(const std::filesystem::path& path,
                                             const SvgLimits& limits) {
    if (path.empty()) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidArgument, "Empty file path"});
    }

    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::NotFound, "SVG file not found: " + path.string()});
    }
    const std::uintmax_t file_size = std::filesystem::file_size(path, ec);
    if (ec) {
        return core::Unexpected(core::Error{core::ErrorCode::IoError, "Cannot stat SVG file"});
    }
    if (file_size > limits.max_file_bytes) {
        return core::Unexpected(core::Error{
            core::ErrorCode::LimitExceeded,
            "SVG file exceeds maximum allowed size of " + std::to_string(limits.max_file_bytes) +
                " bytes"});
    }

    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Cannot open SVG file: " + path.string()});
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) {
        return core::Unexpected(core::Error{core::ErrorCode::IoError, "Error reading SVG file"});
    }

    return parse_svg(buffer.str(), limits);
}

core::Expected<void> save_svg_file(const core::Document& doc, const std::filesystem::path& path,
                                   const SvgWriteOptions& options) {
    auto xml_res = write_svg(doc, options);
    if (!xml_res) {
        return core::Unexpected(xml_res.error());
    }
    return write_file_atomic(path, *xml_res);
}

std::filesystem::path autosave_path_for(const std::filesystem::path& target_path) {
    std::filesystem::path p = target_path;
    p += ".ichnos-autosave.svg";
    return p;
}

core::Expected<void> write_autosave(const core::Document& doc,
                                    const std::filesystem::path& target_path) {
    return save_svg_file(doc, autosave_path_for(target_path));
}

bool has_autosave(const std::filesystem::path& target_path) {
    std::error_code ec;
    const auto p = autosave_path_for(target_path);
    return std::filesystem::exists(p, ec) && !ec && std::filesystem::file_size(p, ec) > 0 && !ec;
}

core::Expected<void> clear_autosave(const std::filesystem::path& target_path) {
    std::error_code ec;
    const auto p = autosave_path_for(target_path);
    if (std::filesystem::exists(p, ec)) {
        std::filesystem::remove(p, ec);
        if (ec) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Failed to remove autosave file"});
        }
    }
    return {};
}

}  // namespace ichnos::svg
