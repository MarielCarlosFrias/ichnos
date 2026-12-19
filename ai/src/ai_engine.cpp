#include "ichnos/ai/ai_engine.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QStandardPaths>
#include <QString>
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <fstream>
#include <limits>
#include <random>
#include <string>
#include <system_error>

#ifdef _WIN32
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# include <windows.h>
#else
# include <dlfcn.h>
#endif

namespace ichnos::ai {

namespace {

#ifdef _WIN32
// Search only the system and the executable's own directory: never the current
// working directory, which an attacker can pre-seed with a malicious DLL
// (DLL hijacking / safe-search-mode).
# ifndef LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR
#  define LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR 0x00000100
# endif
# ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#  define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
# endif
#endif

// Convert a filesystem path to QString without the ANSI-codepage round trip
// that QString::fromStdString(path.string()) does on Windows (non-ASCII paths
// would be mangled). POSIX paths are UTF-8 by convention.
[[nodiscard]] QString path_to_qstring(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.wstring());
#else
    const std::u8string utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()),
                             static_cast<qsizetype>(utf8.size()));
#endif
}

class SharedLibraryGuard {
public:
    explicit SharedLibraryGuard(const char* name) noexcept {
#ifdef _WIN32
        handle_ = LoadLibraryExA(name, nullptr,
                                 LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
#else
        handle_ = dlopen(name, RTLD_LAZY | RTLD_LOCAL);
#endif
    }

    ~SharedLibraryGuard() {
        if (handle_ != nullptr) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(handle_));
#else
            dlclose(handle_);
#endif
        }
    }

    SharedLibraryGuard(const SharedLibraryGuard&) = delete;
    SharedLibraryGuard& operator=(const SharedLibraryGuard&) = delete;

    [[nodiscard]] bool is_loaded() const noexcept {
        return handle_ != nullptr;
    }

    [[nodiscard]] void* symbol(const char* sym) const noexcept {
        if (handle_ == nullptr) {
            return nullptr;
        }
#ifdef _WIN32
        return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_), sym));
#else
        return dlsym(handle_, sym);
#endif
    }

private:
    void* handle_{nullptr};
};

[[nodiscard]] std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

[[nodiscard]] core::Expected<void> validate_model_before_load(
    const std::filesystem::path& model_path, const std::string& expected_sha256) {
    std::error_code ec;
    if (!std::filesystem::exists(model_path, ec) || ec) {
        return core::Unexpected(core::Error{
            core::ErrorCode::NotFound, "AI model file not found: " + model_path.string()});
    }
    const std::uintmax_t sz = std::filesystem::file_size(model_path, ec);
    if (ec || sz == 0 || sz > AiEngine::kMaxModelBytes) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "AI model file size is invalid or too large"});
    }
    if (!expected_sha256.empty()) {
        auto hash_res = AiEngine::compute_file_sha256(model_path);
        if (!hash_res) {
            return core::Unexpected(hash_res.error());
        }
        if (to_lower_ascii(*hash_res) != to_lower_ascii(expected_sha256)) {
            return core::Unexpected(core::Error{
                core::ErrorCode::SecurityViolation,
                "AI model SHA-256 mismatch: expected " + expected_sha256 + ", got " + *hash_res});
        }
    }
    return {};
}

}  // namespace

std::filesystem::path AiEngine::default_models_dir() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty()) {
        return std::filesystem::temp_directory_path() / "ichnos" / "models";
    }
#ifdef _WIN32
    return std::filesystem::path(base.toStdWString()) / "models";
#else
    return std::filesystem::path(base.toStdString()) / "models";
#endif
}

std::vector<ModelSpec> AiEngine::recommended_models() {
    return {
        {
            "u2netp",
            "U2-Netp (Fast Background Removal)",
            ModelKind::BackgroundRemoval,
            "",
            180,
            1024,
            "Apache-2.0",
            "Removes noisy backgrounds before tracing so only the main logo/subject is vectorized.",
            "~4.7 MB",
            "https://huggingface.co/danielgatis/rembg/resolve/main/u2netp.onnx",
        },
        {
            "isnet-general-use",
            "IS-Net (High-Precision Cutout)",
            ModelKind::BackgroundRemoval,
            "",
            420,
            1024,
            "Apache-2.0",
            "Cleaner edge masks for complex illustrations and glowing/semi-transparent icons.",
            "~176 MB",
            "https://huggingface.co/danielgatis/rembg/resolve/main/isnet-general-use.onnx",
        },
        {
            "realesrgan_x2_light",
            "Real-ESRGAN x2 (Logo Upscaler)",
            ModelKind::Upscale2x,
            "",
            256,
            1024,
            "BSD-3-Clause",
            "Sharpens blurry AI-generated PNGs and removes JPEG compression before tracing.",
            "~17 MB",
            "https://huggingface.co/qualcomm/Real-ESRGAN-x4plus/tree/main",
        },
        {
            "anime2sketch",
            "Anime2Sketch (Line-Art Extractor)",
            ModelKind::BackgroundRemoval,
            "",
            300,
            1024,
            "MIT",
            "Extracts clean black-on-white sketch lines for Monochrome and Centerline tracing.",
            "~42 MB",
            "https://huggingface.co/spaces/awportrait/Anime2Sketch/tree/main",
        },
    };
}

AiRuntimeStatus AiEngine::probe_runtime() const {
    AiRuntimeStatus status;
#ifdef _WIN32
    constexpr std::array<const char*, 1> kCandidates{"onnxruntime.dll"};
#else
    constexpr std::array<const char*, 3> kCandidates{
        "libonnxruntime.so", "libonnxruntime.so.1", "/usr/lib/libonnxruntime.so"};
#endif

    for (const char* candidate : kCandidates) {
        SharedLibraryGuard lib(candidate);
        if (lib.is_loaded() && lib.symbol("OrtGetApiBase") != nullptr) {
            status.ort_available = true;
            status.ort_library_path = candidate;
            status.status_message = "ONNX Runtime detected (CPU Execution Provider ready).";
            return status;
        }
    }

    status.ort_available = false;
    status.status_message =
        "ONNX Runtime shared library not found on system. AI features remain disabled; "
        "all core SVG editing and vectorization tools work offline without it.";
    return status;
}

core::Expected<std::string> AiEngine::compute_file_sha256(const std::filesystem::path& path) {
    QFile file(path_to_qstring(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Cannot open file for SHA-256: " + path.string()});
    }
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    if (!hasher.addData(&file)) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed reading file for SHA-256"});
    }
    return hasher.result().toHex().toStdString();
}

core::Expected<InstalledModelInfo> AiEngine::import_model(
    const std::filesystem::path& source_onnx, const std::filesystem::path& models_dir,
    const ModelSpec& spec) {
    if (source_onnx.extension() != ".onnx") {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Model file must have .onnx extension"});
    }
    auto val_res = validate_model_before_load(source_onnx, spec.expected_sha256);
    if (!val_res) {
        return core::Unexpected(val_res.error());
    }

    auto sha_res = compute_file_sha256(source_onnx);
    if (!sha_res) {
        return core::Unexpected(sha_res.error());
    }

    std::error_code ec;
    std::filesystem::create_directories(models_dir, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Cannot create models directory"});
    }

    const std::string target_name =
        spec.id.empty() ? source_onnx.filename().string() : (spec.id + ".onnx");
    const std::filesystem::path dest = models_dir / target_name;
    // Unique temporary name: a fixed ".tmp" suffix is predictable and can be
    // pre-created or symlinked to clobber an unrelated file.
    static std::atomic<std::uint64_t> temp_counter{0};
    std::random_device rd;
    const std::uint64_t rnd =
        (static_cast<std::uint64_t>(rd()) << 32U) ^ static_cast<std::uint64_t>(rd());
    std::filesystem::path tmp = dest;
    tmp += ".tmp." + std::to_string(rnd ^ (temp_counter.fetch_add(1, std::memory_order_relaxed) + 1U));

    if (std::filesystem::exists(tmp, ec)) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Temporary file already exists"});
    }
    std::filesystem::copy_file(source_onnx, tmp,
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to copy model file"});
    }
    std::filesystem::rename(tmp, dest, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to finalize model import"});
    }

    InstalledModelInfo info;
    info.spec = spec;
    info.file_path = dest;
    info.sha256 = *sha_res;
    // "verified" only when the file was actually checked against a known-good
    // expected hash; with no expected hash the digest is merely recorded.
    info.hash_verified = !spec.expected_sha256.empty();
    info.file_size_bytes = std::filesystem::file_size(dest, ec);
    return info;
}

std::vector<InstalledModelInfo> AiEngine::list_installed_models(
    const std::filesystem::path& models_dir) {
    std::vector<InstalledModelInfo> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(models_dir, ec)) {
        return out;
    }
    // Bound the scan: a models directory holding thousands of files must not
    // turn listing into an unbounded SHA-256 marathon.
    constexpr std::size_t kMaxListedModels = 256;
    for (const auto& entry : std::filesystem::directory_iterator(models_dir, ec)) {
        if (out.size() >= kMaxListedModels) {
            break;
        }
        if (!entry.is_regular_file() || entry.path().extension() != ".onnx") {
            continue;
        }
        InstalledModelInfo info;
        info.file_path = entry.path();
        info.spec.id = entry.path().stem().string();
        info.spec.display_name = info.spec.id;
        info.file_size_bytes = entry.file_size(ec);
        // The digest is recorded for identification; there is no expected hash
        // to verify against here, so hash_verified stays false.
        if (auto sha = compute_file_sha256(entry.path())) {
            info.sha256 = *sha;
        }
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(), [](const InstalledModelInfo& a, const InstalledModelInfo& b) {
        return a.spec.id < b.spec.id;
    });
    return out;
}

std::size_t AiEngine::estimate_memory_bytes(std::uint32_t width, std::uint32_t height,
                                            ModelKind kind) noexcept {
    // width*height fits in 64 bits, but the tensor_factor multiply can overflow
    // for pathological dimensions: saturate instead of wrapping to a small value.
    const std::uint64_t pixels =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    // Input float32 NCHW (3ch) + intermediate feature maps + output tensor.
    const std::uint64_t tensor_factor = (kind == ModelKind::Upscale2x) ? 96ULL : 64ULL;
    const std::uint64_t model_overhead = 64ULL * 1024ULL * 1024ULL;
    const std::uint64_t tensor_bytes =
        (pixels != 0ULL) ? std::min(pixels, std::numeric_limits<std::uint64_t>::max() / tensor_factor)
                         * tensor_factor
                         : 0ULL;
    const std::uint64_t total = std::min(model_overhead + tensor_bytes,
                                         std::numeric_limits<std::uint64_t>::max());
    return static_cast<std::size_t>(std::min<std::uint64_t>(total, std::numeric_limits<std::size_t>::max()));
}

core::Expected<trace::ImageBuffer> AiEngine::run_background_removal(
    const trace::ImageBuffer& input, const std::filesystem::path& model_path,
    const std::string& expected_sha256, const std::atomic<bool>* cancel_flag,
    const trace::ProgressCallback& progress) const {
    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "AI task cancelled"});
    }
    if (input.empty() || input.width() > kMaxInputDimension ||
        input.height() > kMaxInputDimension) {
        return core::Unexpected(core::Error{
            core::ErrorCode::LimitExceeded,
            "AI input image must be non-empty and at most 1024x1024 px"});
    }
    if (progress) {
        progress(0.1);
    }

    // Probe the runtime first: it is cheap, and hashing a multi-hundred-MB
    // model is wasted work when ONNX Runtime is not even installed.
    const AiRuntimeStatus rt = probe_runtime();
    if (!rt.ort_available) {
        return core::Unexpected(
            core::Error{core::ErrorCode::UnsupportedFeature, rt.status_message});
    }

    auto val = validate_model_before_load(model_path, expected_sha256);
    if (!val) {
        return core::Unexpected(val.error());
    }

    return core::Unexpected(core::Error{
        core::ErrorCode::UnsupportedFeature,
        "ONNX model session execution requires matching model tensor metadata"});
}

core::Expected<trace::ImageBuffer> AiEngine::run_upscale_2x(
    const trace::ImageBuffer& input, const std::filesystem::path& model_path,
    const std::string& expected_sha256, const std::atomic<bool>* cancel_flag,
    const trace::ProgressCallback& progress) const {
    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "AI task cancelled"});
    }
    if (input.empty() || input.width() > kMaxInputDimension ||
        input.height() > kMaxInputDimension) {
        return core::Unexpected(core::Error{
            core::ErrorCode::LimitExceeded,
            "AI input image must be non-empty and at most 1024x1024 px"});
    }
    if (progress) {
        progress(0.1);
    }

    // Probe the runtime first: it is cheap, and hashing a multi-hundred-MB
    // model is wasted work when ONNX Runtime is not even installed.
    const AiRuntimeStatus rt = probe_runtime();
    if (!rt.ort_available) {
        return core::Unexpected(
            core::Error{core::ErrorCode::UnsupportedFeature, rt.status_message});
    }

    auto val = validate_model_before_load(model_path, expected_sha256);
    if (!val) {
        return core::Unexpected(val.error());
    }

    return core::Unexpected(core::Error{
        core::ErrorCode::UnsupportedFeature,
        "ONNX model session execution requires matching model tensor metadata"});
}

}  // namespace ichnos::ai
