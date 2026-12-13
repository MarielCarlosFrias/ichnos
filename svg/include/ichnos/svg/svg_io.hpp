#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "ichnos/core/document.hpp"
#include "ichnos/core/error.hpp"

namespace ichnos::svg {

/// Security and resource limits enforced when parsing untrusted SVG input.
struct SvgLimits {
    std::size_t max_file_bytes{16U * 1024U * 1024U};  ///< 16 MiB
    double max_dimension{32768.0};
    std::size_t max_nesting_depth{64};
    std::size_t max_node_count{100000};
    std::size_t max_path_segments{250000};
};

/// Result of parsing an SVG document, including non-fatal sanitization warnings.
struct SvgParseResult {
    core::Document document;
    std::vector<std::string> warnings;
};

/// Options controlling deterministic SVG serialization.
struct SvgWriteOptions {
    int precision{3};
    bool indent{true};
    bool compact_styles{true};
};

/// Parses an untrusted SVG string into a Document, stripping unsafe elements/attributes.
[[nodiscard]] core::Expected<SvgParseResult> parse_svg(std::string_view xml,
                                                       const SvgLimits& limits = {});

/// Loads and parses an SVG file from disk while enforcing SvgLimits.
[[nodiscard]] core::Expected<SvgParseResult> load_svg_file(const std::filesystem::path& path,
                                                           const SvgLimits& limits = {});

/// Serializes a Document into a clean, deterministic, browser/editor-compatible SVG string.
[[nodiscard]] core::Expected<std::string> write_svg(const core::Document& doc,
                                                    const SvgWriteOptions& options = {});

/// Atomically writes a serialized SVG Document to disk (temp file + rename).
[[nodiscard]] core::Expected<void> save_svg_file(const core::Document& doc,
                                                 const std::filesystem::path& path,
                                                 const SvgWriteOptions& options = {});

/// Atomically writes arbitrary text content to target path using temp file + rename.
[[nodiscard]] core::Expected<void> write_file_atomic(const std::filesystem::path& path,
                                                     std::string_view content);

/// Resolves user_path inside base_dir and rejects path traversal ("..") escaping base_dir.
[[nodiscard]] core::Expected<std::filesystem::path> resolve_safe_path(
    const std::filesystem::path& base_dir, const std::filesystem::path& user_path);

/// Returns the autosave sidecar path associated with a project/SVG file path.
[[nodiscard]] std::filesystem::path autosave_path_for(const std::filesystem::path& target_path);

/// Atomically writes an autosave snapshot for crash recovery.
[[nodiscard]] core::Expected<void> write_autosave(const core::Document& doc,
                                                  const std::filesystem::path& target_path);

/// Returns true if a non-empty autosave recovery file exists for target_path.
[[nodiscard]] bool has_autosave(const std::filesystem::path& target_path);

/// Removes the autosave file for target_path if present.
[[nodiscard]] core::Expected<void> clear_autosave(const std::filesystem::path& target_path);

}  // namespace ichnos::svg
