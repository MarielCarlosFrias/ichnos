#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"
#include "ichnos/trace/image.hpp"

namespace ichnos::trace::detail {

struct QuantizedImage {
    std::vector<core::Color> palette;
    std::vector<std::int32_t> labels;  ///< -1 = transparent, 0..palette.size()-1 = color index.
    std::vector<std::size_t> counts;   ///< Pixel count per palette index.
};

/// Applies a light deterministic 3x3 edge-preserving filter to RGBA data.
[[nodiscard]] std::vector<std::uint8_t> denoise_rgba(const ImageBuffer& image, double strength);

/// Deterministically quantizes opaque pixels using 15-bit histogram Median Cut + k-means refinement.
[[nodiscard]] core::Expected<QuantizedImage> quantize_colors(
    const std::vector<std::uint8_t>& rgba, std::uint32_t width, std::uint32_t height,
    std::size_t max_colors, bool auto_colors, const std::atomic<bool>* cancel_flag = nullptr);

}  // namespace ichnos::trace::detail
