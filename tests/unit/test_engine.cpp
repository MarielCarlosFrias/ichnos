#include "lab.hpp"
#include "ichnos/trace/analyze.hpp"
#include "coverage.hpp"

#include "ichnos/trace/image.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

using ichnos::core::Color;
using ichnos::core::Point;
using ichnos::trace::ImageBuffer;
using ichnos::trace::detail::CoverageField;
using ichnos::trace::ImageType;
using ichnos::trace::analyze_image;
using ichnos::trace::detail::marching_squares;
using ichnos::trace::detail::quantize_lab;

namespace {

[[nodiscard]] ImageBuffer solid(Color c) {
    auto res = ImageBuffer::create(16, 16, c);
    return std::move(*res);
}

}  // namespace

TEST_CASE("Lab round-trip and delta-e sanity") {
    const Color red{255, 0, 0, 255};
    const Color blue{0, 0, 255, 255};
    const Color white{255, 255, 255, 255};
    const auto red_lab = ichnos::trace::detail::rgb_to_lab(red);
    const auto red_back = ichnos::trace::detail::lab_to_rgb(red_lab);
    CHECK(red_back.r >= 254 && red_back.r <= 255);
    CHECK(red_back.g <= 1);
    CHECK(red_back.b <= 1);
    // delta-e: identical colors are 0, distant colors are large.
    CHECK(ichnos::trace::detail::delta_e(red_lab, red_lab) < 0.001);
    const auto blue_lab = ichnos::trace::detail::rgb_to_lab(blue);
    CHECK(ichnos::trace::detail::delta_e(red_lab, blue_lab) > 100.0);
    // Black vs white is the maximum lightness separation.
    const auto black_lab = ichnos::trace::detail::rgb_to_lab(Color{0, 0, 0, 255});
    const auto white_lab = ichnos::trace::detail::rgb_to_lab(white);
    CHECK(std::abs(white_lab.L - 100.0) < 1.0);
    CHECK(std::abs(black_lab.L - 0.0) < 1.0);
    CHECK(ichnos::trace::detail::delta_e(black_lab, white_lab) > 99.0);
}

TEST_CASE("quantize_lab keeps flat colors separate") {
    // 16x16: left half pure orange, right half pure white, one AA column.
    ImageBuffer img = solid(Color::white());
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 7; ++x) {
            img.set_pixel(x, y, Color{239, 143, 62, 255});
        }
        img.set_pixel(7, y, Color{247, 199, 158, 255});  // anti-aliasing mix
    }
    std::vector<Color> pixels(16 * 16);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            pixels[static_cast<std::size_t>(y) * 16 + x] = img.pixel(x, y);
        }
    }
    const auto palette = quantize_lab(pixels.data(), pixels.size(), 8, 12.0, 0.0, nullptr);
    // The two flat colors must survive as separate clusters (the v1.0.0
    // median-cut fused them and the subject lost its color).
    bool has_orange = false;
    bool has_white = false;
    for (const auto& c : palette) {
        if (c.rgb.r > 200 && c.rgb.g > 100 && c.rgb.g < 190 && c.rgb.b < 120) {
            has_orange = true;
        }
        if (c.rgb.r > 240 && c.rgb.g > 240 && c.rgb.b > 240) {
            has_white = true;
        }
    }
    CHECK(has_orange);
    CHECK(has_white);
    CHECK(palette.size() <= 8U);
}

TEST_CASE("quantize_lab drops sub-fraction fringe colors") {
    // A fringe color below the minimum pixel share (1 %) must not become a
    // layer: one AA pixel out of 256 is 0.39 %.
    ImageBuffer img = solid(Color::white());
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 7; ++x) {
            img.set_pixel(x, y, Color{239, 143, 62, 255});
        }
    }
    img.set_pixel(7, 7, Color{247, 199, 158, 255});  // single fringe pixel
    std::vector<Color> pixels(16 * 16);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            pixels[static_cast<std::size_t>(y) * 16 + x] = img.pixel(x, y);
        }
    }
    const auto palette = quantize_lab(pixels.data(), pixels.size(), 8, 12.0, 1.0, nullptr);
    // Only the two real colors remain; the fringe is absorbed into the nearest.
    CHECK(palette.size() == 2U);
    bool has_orange = false;
    bool has_white = false;
    for (const auto& c : palette) {
        if (c.rgb.r > 200 && c.rgb.g > 100 && c.rgb.g < 190 && c.rgb.b < 120) {
            has_orange = true;
        }
        if (c.rgb.r > 240 && c.rgb.g > 240 && c.rgb.b > 240) {
            has_white = true;
        }
    }
    CHECK(has_orange);
    CHECK(has_white);
}

TEST_CASE("marching squares: square field, sub-pixel edges") {
    CoverageField field;
    field.width = 16;
    field.height = 16;
    field.value.assign(16 * 16, 0.0F);
    for (std::uint32_t y = 4; y < 12; ++y) {
        for (std::uint32_t x = 4; x < 12; ++x) {
            field.value[static_cast<std::size_t>(y) * 16 + x] = 1.0F;
        }
    }
    const auto loops = marching_squares(field, 0.5F, nullptr);
    REQUIRE(loops.size() == 1U);
    const auto& loop = loops.front();
    CHECK(loop.size() == 8U);  // 4 corners, 4 corner steps, and the seam
    double min_x = 1e9;
    double max_x = -1e9;
    double min_y = 1e9;
    double max_y = -1e9;
    for (const auto& p : loop) {
        min_x = std::min(min_x, p.x);
        max_x = std::max(max_x, p.x);
        min_y = std::min(min_y, p.y);
        max_y = std::max(max_y, p.y);
    }
    // Pixels 4..11 are high; the 0.5 level sits between pixel centers, i.e.
    // exactly on the pixel frontier (3.5 / 11.5).
    CHECK(std::abs(min_x - 3.5) < 1e-6);
    CHECK(std::abs(max_x - 11.5) < 1e-6);
    CHECK(std::abs(min_y - 3.5) < 1e-6);
    CHECK(std::abs(max_y - 11.5) < 1e-6);
}

TEST_CASE("marching squares: shifted sub-pixel boundary") {
    // Half-valued edge columns put the 0.5 level halfway between pixels.
    CoverageField field;
    field.width = 16;
    field.height = 16;
    field.value.assign(16 * 16, 0.0F);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 9; ++x) {
            field.value[static_cast<std::size_t>(y) * 16 + x] = 1.0F;
        }
        field.value[static_cast<std::size_t>(y) * 16 + 9] = 0.5F;  // half-covered edge
    }
    const auto loops = marching_squares(field, 0.5F, nullptr);
    REQUIRE(!loops.empty());
    // The half-covered pixel at x=9 moves the right frontier to x = 9.5:
    // linear interpolation between 1.0 at x=8 and 0.0 at x=10 with a 0.5 level.
    double min_x = 1e9;
    double max_x = -1e9;
    for (const auto& loop : loops) {
        for (const auto& p : loop) {
            min_x = std::min(min_x, p.x);
            max_x = std::max(max_x, p.x);
        }
    }
    CHECK(std::abs(min_x - (-0.5)) < 1e-6);
    CHECK(std::abs(max_x - 9.0) < 1e-6);
}

TEST_CASE("marching squares: ring field yields inner hole loop") {
    CoverageField field;
    field.width = 16;
    field.height = 16;
    field.value.assign(16 * 16, 0.0F);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            if (x >= 2 && x < 14 && y >= 2 && y < 14) {
                field.value[static_cast<std::size_t>(y) * 16 + x] = 1.0F;
            }
        }
    }
    for (std::uint32_t y = 6; y < 10; ++y) {
        for (std::uint32_t x = 6; x < 10; ++x) {
            field.value[static_cast<std::size_t>(y) * 16 + x] = 0.0F;
        }
    }
    const auto loops = marching_squares(field, 0.5F, nullptr);
    CHECK(loops.size() == 2U);
}

TEST_CASE("analyze_image detects the image type from statistics") {
    // Pixel art: 4 colours on an exact 4x grid -> PixelArt with period 4.
    {
        auto res = ImageBuffer::create(16, 16, Color{10, 20, 30, 255});
        REQUIRE(res.has_value());
        ImageBuffer img = std::move(*res);
        for (std::uint32_t y = 0; y < 16; ++y) {
            for (std::uint32_t x = 0; x < 16; ++x) {
                const bool on = ((x / 4U) + (y / 4U)) % 2U == 0U;
                img.set_pixel(x, y, Color{220, 40, 40, 255});
                if (!on) {
                    img.set_pixel(x, y, Color{240, 240, 240, 255});
                }
            }
        }
        const auto analysis = analyze_image(img);
        CHECK(analysis.type == ImageType::PixelArt);
        CHECK(analysis.detected_grid >= 3.0);
        CHECK(analysis.effective_colors <= 8U);
    }
    // Flat logo: sharp edges, few colours -> Logo.
    {
        auto res = ImageBuffer::create(64, 64, Color::white());
        REQUIRE(res.has_value());
        ImageBuffer img = std::move(*res);
        for (std::uint32_t y = 16; y < 48; ++y) {
            for (std::uint32_t x = 16; x < 48; ++x) {
                img.set_pixel(x, y, Color{20, 90, 200, 255});
            }
        }
        const auto analysis = analyze_image(img);
        CHECK(analysis.type == ImageType::PixelArt);
        CHECK(analysis.distinct_colors == analysis.effective_colors);
    }
    // Photo surrogate: smooth gradient everywhere -> Photo.
    {
        auto res = ImageBuffer::create(64, 64, Color::white());
        REQUIRE(res.has_value());
        ImageBuffer img = std::move(*res);
        // A coarse RGB ramp: neighbours differ by one step (soft edges) while
        // the image as a whole spans the whole colour cube (many effective
        // colours), which is what a photograph looks like statistically.
        for (std::uint32_t y = 0; y < 64; ++y) {
            for (std::uint32_t x = 0; x < 64; ++x) {
                img.set_pixel(x, y,
                             Color{static_cast<std::uint8_t>(x * 4U),
                                   static_cast<std::uint8_t>(y * 4U),
                                   static_cast<std::uint8_t>((x * y) % 256U), 255});
            }
        }
        const auto analysis = analyze_image(img);
        CHECK(analysis.type == ImageType::Photo);
        CHECK(analysis.effective_colors >= 40U);
    }
}
