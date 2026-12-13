#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/object.hpp"
#include "ichnos/core/types.hpp"
#include "ichnos/trace/image.hpp"

namespace ichnos::trace::detail {

struct SpriteColorRects {
    core::Color color;
    std::vector<core::RectGeometry> rects;
};

struct SpriteFrameBox {
    std::uint32_t x{0};
    std::uint32_t y{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
};

/// Detects integer nearest-neighbor upscaling factor (returns >= 1).
[[nodiscard]] std::uint32_t detect_pixel_scale(const ImageBuffer& image) noexcept;

/// Downsamples an upscaled sprite to its true pixel grid.
[[nodiscard]] core::Expected<ImageBuffer> downsample_grid(const ImageBuffer& image,
                                                          std::uint32_t scale);

/// Applies Scale2x (EPX) edge-directed 2x pixel-art smoothing.
[[nodiscard]] core::Expected<ImageBuffer> apply_scale2x(const ImageBuffer& image);

/// Merges contiguous same-color pixels into maximal rectangles in deterministic order.
[[nodiscard]] std::vector<SpriteColorRects> extract_merged_rects(
    const ImageBuffer& grid, double unit_scale, const std::atomic<bool>* cancel_flag = nullptr);

/// Detects individual sprite bounding boxes on a spritesheet separated by transparency.
[[nodiscard]] core::Expected<std::vector<SpriteFrameBox>> detect_sprite_frames(
    const ImageBuffer& sheet, const std::atomic<bool>* cancel_flag = nullptr);

/// Crops a sub-region out of an ImageBuffer.
[[nodiscard]] core::Expected<ImageBuffer> crop_image(const ImageBuffer& image,
                                                     const SpriteFrameBox& box);

}  // namespace ichnos::trace::detail
