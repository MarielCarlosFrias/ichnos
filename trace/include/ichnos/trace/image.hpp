#pragma once

#include <cstdint>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::trace {

/// Immutable or mutable RGBA8 raster image buffer for vectorization.
class ImageBuffer {
public:
    static constexpr std::uint32_t kMaxDimension = 16384;

    ImageBuffer() = default;

    [[nodiscard]] static core::Expected<ImageBuffer> create(std::uint32_t width,
                                                            std::uint32_t height,
                                                            core::Color fill = core::Color::white());

    [[nodiscard]] static core::Expected<ImageBuffer> from_rgba(std::uint32_t width,
                                                               std::uint32_t height,
                                                               std::vector<std::uint8_t> rgba);

    [[nodiscard]] std::uint32_t width() const noexcept {
        return width_;
    }

    [[nodiscard]] std::uint32_t height() const noexcept {
        return height_;
    }

    [[nodiscard]] bool empty() const noexcept {
        return width_ == 0 || height_ == 0;
    }

    [[nodiscard]] const std::vector<std::uint8_t>& data() const noexcept {
        return rgba_;
    }

    [[nodiscard]] core::Color pixel(std::uint32_t x, std::uint32_t y) const noexcept;
    void set_pixel(std::uint32_t x, std::uint32_t y, core::Color c) noexcept;

    /// Converts RGBA to 8-bit perceptual luminance (0..255). Transparent pixels become 255 (white).
    [[nodiscard]] std::vector<std::uint8_t> to_luminance() const;

private:
    std::uint32_t width_{0};
    std::uint32_t height_{0};
    std::vector<std::uint8_t> rgba_;

    ImageBuffer(std::uint32_t w, std::uint32_t h, std::vector<std::uint8_t> data)
        : width_(w), height_(h), rgba_(std::move(data)) {}
};

}  // namespace ichnos::trace
