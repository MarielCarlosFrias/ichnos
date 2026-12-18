#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "ichnos/core/types.hpp"

namespace ichnos::trace::detail {

// Continuous per-color coverage field and sub-pixel contour extraction
// (ADR 0004). The field is the pixel's normalized membership in a color, so
// anti-aliased pixels carry fractional values and the 0.5 level sits exactly
// on the perceptual color boundary instead of on a binarized pixel frontier.

struct CoverageField {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<float> value;  ///< Row-major, width*height, values in [0, 1].

    [[nodiscard]] float at(std::uint32_t x, std::uint32_t y) const noexcept {
        if (x >= width || y >= height) {
            return 0.0F;
        }
        return value[static_cast<std::size_t>(y) * width + x];
    }
};

/// Extracts closed sub-pixel contours at the given level (default 0.5) using
/// marching squares with linear interpolation along cell edges. When
/// `cancelled` is non-null it is set to true if the scan was interrupted; the
/// returned vector is then incomplete and callers must abort, not fit it.
[[nodiscard]] std::vector<std::vector<core::Point>> marching_squares(
    const CoverageField& field, float level, const std::atomic<bool>* cancel_flag,
    bool* cancelled = nullptr);

/// Implementation over an already padded field (internal).
[[nodiscard]] std::vector<std::vector<core::Point>> marching_squares_impl(
    const CoverageField& field, float level, const std::atomic<bool>* cancel_flag,
    bool* cancelled = nullptr);

}  // namespace ichnos::trace::detail
