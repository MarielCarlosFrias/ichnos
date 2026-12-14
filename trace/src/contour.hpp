#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::trace::detail {

/// Removes 4-connected foreground components smaller than min_area pixels.
/// Returns the number of speckles removed.
std::size_t remove_small_speckles(std::vector<std::uint8_t>& mask, std::uint32_t width,
                                  std::uint32_t height, std::size_t min_area);

/// Extracts closed boundary contours (both outer and hole loops) from a binary mask (0 or 1).
[[nodiscard]] core::Expected<std::vector<std::vector<core::Point>>> extract_contours(
    const std::vector<std::uint8_t>& mask, std::uint32_t width, std::uint32_t height,
    const std::atomic<bool>* cancel_flag = nullptr);

/// Relaxes pixel-grid staircase artifacts into smooth subpixel points while preserving macro corners.
[[nodiscard]] std::vector<core::Point> relax_pixel_contour(const std::vector<core::Point>& poly,
                                                           int passes = 2);

}  // namespace ichnos::trace::detail
