#include "ichnos/svg/svg_io.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <cstdint>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <filesystem>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace ichnos::svg {

namespace {

#ifdef _WIN32
std::atomic<std::uint64_t> g_temp_counter{0};
#endif

#ifdef _WIN32
[[nodiscard]] std::string random_suffix() {
    const std::uint64_t seq = g_temp_counter.fetch_add(1, std::memory_order_relaxed);
    std::random_device rd;
    const std::uint64_t rnd =
        (static_cast<std::uint64_t>(rd()) << 32U) ^ static_cast<std::uint64_t>(rd());
    return std::to_string(rnd ^ seq);
}
#endif

#ifdef _WIN32

core::Expected<void> write_file_atomic_impl(const std::filesystem::path& path,
                                            std::string_view content,
                                            const std::filesystem::path& parent) {
    std::filesystem::path temp_path;
    std::error_code ec;
    bool created = false;
    for (int attempt = 0; attempt < 16; ++attempt) {
        temp_path = parent / (path.filename().string() + ".tmp." + random_suffix());
        // Avoid clobbering an existing file or following a pre-created symlink.
        const bool already_exists = std::filesystem::exists(temp_path, ec);
        if (ec || already_exists) {
            ec.clear();
            continue;
        }
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc | std::ios::out);
        if (!out.is_open()) {
            continue;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        const bool ok = out.good();
        out.close();
        if (!ok) {
            std::filesystem::remove(temp_path, ec);
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Failed writing to temporary file"});
        }
        created = true;
        break;
    }
    if (!created) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to create a unique temporary file"});
    }

    std::filesystem::rename(temp_path, path, ec);
    if (ec) {
        std::filesystem::remove(temp_path, ec);
        return core::Unexpected(core::Error{core::ErrorCode::IoError,
                                            "Failed to atomically rename temporary file"});
    }
    return {};
}

#else

core::Expected<void> write_file_atomic_impl(const std::filesystem::path& path,
                                            std::string_view content,
                                            const std::filesystem::path& parent) {
    // Preserve the target's permission bits when replacing an existing regular file.
    mode_t mode = 0600;
    struct stat existing {};
    if (::stat(path.c_str(), &existing) == 0 && S_ISREG(existing.st_mode)) {
        mode = static_cast<mode_t>(existing.st_mode & 07777);
    }

    std::string tmpl = (parent / (path.filename().string() + ".tmp.XXXXXX")).string();
    std::vector<char> name_buf(tmpl.begin(), tmpl.end());
    name_buf.push_back('\0');

    int fd = ::mkstemp(name_buf.data());
    if (fd < 0) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to create a unique temporary file"});
    }
    const std::filesystem::path temp_path(name_buf.data());

    auto cleanup = [&]() {
        if (fd >= 0) {
            (void)::close(fd);
            fd = -1;
        }
        std::error_code rm_ec;
        std::filesystem::remove(temp_path, rm_ec);
    };

    if (::fchmod(fd, mode) != 0) {
        cleanup();
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to set temporary file permissions"});
    }

    const char* data = content.data();
    std::size_t remaining = content.size();
    while (remaining > 0) {
        const ssize_t written = ::write(fd, data, remaining);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            cleanup();
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Failed writing to temporary file"});
        }
        if (written == 0) {
            cleanup();
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Short write to temporary file"});
        }
        const auto n = static_cast<std::size_t>(written);
        data += n;
        remaining -= n;
    }

    if (::fsync(fd) != 0) {
        cleanup();
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to fsync temporary file"});
    }
    if (::close(fd) != 0) {
        fd = -1;
        cleanup();
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to close temporary file"});
    }
    fd = -1;

    if (::rename(temp_path.c_str(), path.c_str()) != 0) {
        cleanup();
        return core::Unexpected(core::Error{core::ErrorCode::IoError,
                                            "Failed to atomically rename temporary file"});
    }

    // Best-effort durability: fsync the parent directory so the rename survives a crash.
    int dir_fd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd >= 0) {
        (void)::fsync(dir_fd);
        (void)::close(dir_fd);
    }
    return {};
}

#endif

}  // namespace

core::Expected<std::filesystem::path> resolve_safe_path(const std::filesystem::path& base_dir,
                                                        const std::filesystem::path& user_path) {
    if (base_dir.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Base directory is empty"});
    }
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
    const std::filesystem::path abs_base = std::filesystem::absolute(base_dir, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to resolve base directory"});
    }
    const std::filesystem::path canon_base = std::filesystem::weakly_canonical(abs_base, ec);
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
    if (!canon_base.is_absolute() || !candidate.is_absolute()) {
        return core::Unexpected(core::Error{core::ErrorCode::SecurityViolation,
                                            "Resolved path is not absolute"});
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
    std::filesystem::path parent = path.parent_path();
    if (parent.empty()) {
        parent = ".";
    }
    if (!std::filesystem::exists(parent, ec)) {
        if (ec) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Cannot inspect parent directory"});
        }
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Cannot create parent directory"});
        }
    }

    return write_file_atomic_impl(path, content, parent);
}

core::Expected<SvgParseResult> load_svg_file(const std::filesystem::path& path,
                                             const SvgLimits& limits) {
    if (path.empty()) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidArgument, "Empty file path"});
    }

    const std::size_t cap = limits.max_file_bytes;
    std::vector<char> chunk(64U * 1024U);
    std::string data;

#ifdef _WIN32
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::NotFound, "SVG file not found: " + path.string()});
    }
    if (!std::filesystem::is_regular_file(status)) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "SVG path is not a regular file"});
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
    while (in) {
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = in.gcount();
        if (got <= 0) {
            break;
        }
        const auto n = static_cast<std::size_t>(got);
        if (data.size() + n > cap) {
            return core::Unexpected(core::Error{
                core::ErrorCode::LimitExceeded,
                "SVG file exceeds maximum allowed size of " +
                    std::to_string(limits.max_file_bytes) + " bytes"});
        }
        data.append(chunk.data(), n);
    }
    if (in.bad()) {
        return core::Unexpected(core::Error{core::ErrorCode::IoError, "Error reading SVG file"});
    }
#else
    // Read at most one byte past the cap so oversized files are detected even
    // when fstat reports a stale size.
    const std::size_t read_limit = (cap == std::numeric_limits<std::size_t>::max()) ? cap : cap + 1U;
    int flags = O_RDONLY;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
#ifdef O_NONBLOCK
    flags |= O_NONBLOCK;
#endif
    const int fd = ::open(path.c_str(), flags);
    if (fd < 0) {
        if (errno == ENOENT) {
            return core::Unexpected(
                core::Error{core::ErrorCode::NotFound, "SVG file not found: " + path.string()});
        }
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Cannot open SVG file: " + path.string()});
    }

    auto close_fd = [&]() {
        (void)::close(fd);
    };

    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        close_fd();
        return core::Unexpected(core::Error{core::ErrorCode::IoError, "Cannot stat SVG file"});
    }
    if (!S_ISREG(st.st_mode)) {
        close_fd();
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "SVG path is not a regular file"});
    }
    if (st.st_size > 0 && static_cast<std::uintmax_t>(st.st_size) > limits.max_file_bytes) {
        close_fd();
        return core::Unexpected(core::Error{
            core::ErrorCode::LimitExceeded,
            "SVG file exceeds maximum allowed size of " + std::to_string(limits.max_file_bytes) +
                " bytes"});
    }

    std::size_t allowance = read_limit;
    while (allowance > 0) {
        const std::size_t to_read = std::min(chunk.size(), allowance);
        const ssize_t got = ::read(fd, chunk.data(), to_read);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            close_fd();
            return core::Unexpected(core::Error{core::ErrorCode::IoError, "Error reading SVG file"});
        }
        if (got == 0) {
            break;
        }
        const auto n = static_cast<std::size_t>(got);
        data.append(chunk.data(), n);
        allowance -= n;
        if (data.size() > cap) {
            close_fd();
            return core::Unexpected(core::Error{
                core::ErrorCode::LimitExceeded,
                "SVG file exceeds maximum allowed size of " +
                    std::to_string(limits.max_file_bytes) + " bytes"});
        }
    }
    close_fd();
#endif

    return parse_svg(data, limits);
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
    if (!std::filesystem::exists(p, ec)) {
        return false;
    }
    if (ec) {
        return false;
    }
    const auto status = std::filesystem::status(p, ec);
    if (ec || !std::filesystem::is_regular_file(status)) {
        return false;
    }
    const std::uintmax_t size = std::filesystem::file_size(p, ec);
    return !ec && size > 0;
}

core::Expected<void> clear_autosave(const std::filesystem::path& target_path) {
    std::error_code ec;
    const auto p = autosave_path_for(target_path);
    const bool present = std::filesystem::exists(p, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to inspect autosave file"});
    }
    if (!present) {
        return {};
    }
    std::filesystem::remove(p, ec);
    if (ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to remove autosave file"});
    }
    return {};
}

}  // namespace ichnos::svg
