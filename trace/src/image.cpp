#include "ichnos/trace/image.hpp"

#include <algorithm>
#include <cstddef>

namespace ichnos::trace {

core::Expected<ImageBuffer> ImageBuffer::create(std::uint32_t width, std::uint32_t height,
                                                core::Color fill) {
    if (width == 0 || height == 0 || width > kMaxDimension || height > kMaxDimension) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "Image dimensions out of valid range"});
    }
    const std::size_t pixel_count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<std::uint8_t> data(pixel_count * 4U);
    for (std::size_t i = 0; i < pixel_count; ++i) {
        data[i * 4U + 0U] = fill.r;
        data[i * 4U + 1U] = fill.g;
        data[i * 4U + 2U] = fill.b;
        data[i * 4U + 3U] = fill.a;
    }
    return ImageBuffer(width, height, std::move(data));
}

core::Expected<ImageBuffer> ImageBuffer::from_rgba(std::uint32_t width, std::uint32_t height,
                                                   std::vector<std::uint8_t> rgba) {
    if (width == 0 || height == 0 || width > kMaxDimension || height > kMaxDimension) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "Image dimensions out of valid range"});
    }
    const std::size_t expected_size =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
    if (rgba.size() != expected_size) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "RGBA buffer size mismatch"});
    }
    return ImageBuffer(width, height, std::move(rgba));
}

core::Color ImageBuffer::pixel(std::uint32_t x, std::uint32_t y) const noexcept {
    if (x >= width_ || y >= height_) {
        return core::Color::transparent();
    }
    const std::size_t idx =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + x) * 4U;
    return {rgba_[idx], rgba_[idx + 1U], rgba_[idx + 2U], rgba_[idx + 3U]};
}

void ImageBuffer::set_pixel(std::uint32_t x, std::uint32_t y, core::Color c) noexcept {
    if (x >= width_ || y >= height_) {
        return;
    }
    const std::size_t idx =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + x) * 4U;
    rgba_[idx + 0U] = c.r;
    rgba_[idx + 1U] = c.g;
    rgba_[idx + 2U] = c.b;
    rgba_[idx + 3U] = c.a;
}

std::vector<std::uint8_t> ImageBuffer::to_luminance() const {
    const std::size_t count = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
    std::vector<std::uint8_t> lum(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t r = rgba_[i * 4U + 0U];
        const std::uint32_t g = rgba_[i * 4U + 1U];
        const std::uint32_t b = rgba_[i * 4U + 2U];
        const std::uint32_t a = rgba_[i * 4U + 3U];
        // Blend over white background when alpha < 255.
        const std::uint32_t y_fg = (77U * r + 150U * g + 29U * b) >> 8U;
        const std::uint32_t y_blended = (y_fg * a + 255U * (255U - a)) / 255U;
        lum[i] = static_cast<std::uint8_t>(std::min<std::uint32_t>(y_blended, 255U));
    }
    return lum;
}

}  // namespace ichnos::trace
