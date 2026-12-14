#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::ai {

enum class ModelKind : std::uint8_t {
    BackgroundRemoval,
    Upscale2x,
};

struct ModelSpec {
    std::string id;
    std::string display_name;
    ModelKind kind{ModelKind::BackgroundRemoval};
    std::string expected_sha256;  ///< Optional hex SHA-256; empty = accept any user-imported hash.
    std::size_t estimated_ram_mb{256};
    std::uint32_t max_input_dim{1024};
    std::string license;
    std::string purpose;
    std::string approx_size;
    std::string source_url;
};

struct InstalledModelInfo {
    ModelSpec spec;
    std::filesystem::path file_path;
    std::string sha256;
    bool hash_verified{false};
    std::uintmax_t file_size_bytes{0};
};

struct AiRuntimeStatus {
    bool ort_available{false};
    std::string ort_library_path;
    bool gpu_provider_available{false};
    std::string status_message;
};

/// Optional, 100% offline AI engine using dynamically loaded ONNX Runtime.
/// Disabled by default; Ichnos operates completely without it.
class AiEngine {
public:
    static constexpr std::uint32_t kMaxInputDimension = 1024;
    static constexpr std::uintmax_t kMaxModelBytes = 256ULL * 1024ULL * 1024ULL;

    /// Returns the default user directory for offline AI models.
    [[nodiscard]] static std::filesystem::path default_models_dir();

    /// Returns metadata for recommended lightweight open-source models (not bundled).
    [[nodiscard]] static std::vector<ModelSpec> recommended_models();

    /// Dynamically probes for ONNX Runtime shared library without crashing if absent.
    [[nodiscard]] AiRuntimeStatus probe_runtime() const;

    /// Computes lowercase hex SHA-256 of a local file.
    [[nodiscard]] static core::Expected<std::string> compute_file_sha256(
        const std::filesystem::path& path);

    /// Validates, hashes, and copies a user-supplied .onnx model into models_dir atomically.
    [[nodiscard]] static core::Expected<InstalledModelInfo> import_model(
        const std::filesystem::path& source_onnx, const std::filesystem::path& models_dir,
        const ModelSpec& spec);

    /// Lists installed .onnx models in models_dir with their SHA-256 and size.
    [[nodiscard]] static std::vector<InstalledModelInfo> list_installed_models(
        const std::filesystem::path& models_dir);

    /// Estimates peak working memory (bytes) for running inference on (width x height).
    [[nodiscard]] static std::size_t estimate_memory_bytes(std::uint32_t width,
                                                           std::uint32_t height,
                                                           ModelKind kind) noexcept;

    /// Runs background removal on an image <= 1024 px using a verified .onnx model.
    [[nodiscard]] core::Expected<trace::ImageBuffer> run_background_removal(
        const trace::ImageBuffer& input, const std::filesystem::path& model_path,
        const std::string& expected_sha256 = {}, const std::atomic<bool>* cancel_flag = nullptr,
        const trace::ProgressCallback& progress = {}) const;

    /// Runs 2x upscaling on an image <= 1024 px using a verified .onnx model.
    [[nodiscard]] core::Expected<trace::ImageBuffer> run_upscale_2x(
        const trace::ImageBuffer& input, const std::filesystem::path& model_path,
        const std::string& expected_sha256 = {}, const std::atomic<bool>* cancel_flag = nullptr,
        const trace::ProgressCallback& progress = {}) const;
};

}  // namespace ichnos::ai
