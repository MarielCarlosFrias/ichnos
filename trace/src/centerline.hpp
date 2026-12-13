#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::trace::detail {

struct SkeletonPolyline {
    std::vector<core::Point> points;
    bool closed{false};
};

/// Applies Zhang-Suen thinning to a binary mask (0/1) and extracts 8-connected polylines.
[[nodiscard]] core::Expected<std::vector<SkeletonPolyline>> extract_centerlines(
    std::vector<std::uint8_t> mask, std::uint32_t width, std::uint32_t height,
    const std::atomic<bool>* cancel_flag = nullptr);

}  // namespace ichnos::trace::detail
