#include <chrono>
#include <cstdint>
#include <iostream>

#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/trace.hpp"

namespace {

[[nodiscard]] ichnos::trace::ImageBuffer make_logo_1024() {
    auto res = ichnos::trace::ImageBuffer::create(1024, 1024, ichnos::core::Color::white());
    auto img = std::move(*res);
    for (std::uint32_t y = 0; y < 1024; ++y) {
        for (std::uint32_t x = 0; x < 1024; ++x) {
            const double dx = static_cast<double>(x) - 512.0;
            const double dy = static_cast<double>(y) - 512.0;
            const double r2 = dx * dx + dy * dy;
            if (r2 <= 420.0 * 420.0 && r2 >= 260.0 * 260.0) {
                img.set_pixel(x, y, ichnos::core::Color{24, 48, 96, 255});
            } else if (r2 < 180.0 * 180.0) {
                img.set_pixel(x, y, ichnos::core::Color{230, 80, 40, 255});
            }
        }
    }
    return img;
}

[[nodiscard]] ichnos::trace::ImageBuffer make_sprite_64() {
    auto res = ichnos::trace::ImageBuffer::create(64, 64, ichnos::core::Color::transparent());
    auto img = std::move(*res);
    for (std::uint32_t y = 8; y < 56; ++y) {
        for (std::uint32_t x = 8; x < 56; ++x) {
            const bool border = (x == 8 || x == 55 || y == 8 || y == 55);
            img.set_pixel(x, y,
                          border ? ichnos::core::Color{20, 20, 20, 255}
                                 : ichnos::core::Color{80, 200, 120, 255});
        }
    }
    return img;
}

void run_case(const char* name, const ichnos::trace::ImageBuffer& img,
              const ichnos::trace::TraceOptions& opts) {
    const auto t0 = std::chrono::steady_clock::now();
    auto res = ichnos::trace::trace_image(img, opts);
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    if (!res) {
        std::cerr << name << " FAILED: " << res.error().message << '\n';
        return;
    }
    auto svg = ichnos::svg::write_svg(res->document);
    const std::size_t bytes = svg ? svg->size() : 0;

    std::cout << name << ": " << ms << " ms | nodes=" << res->stats.node_count
              << " | colors=" << res->stats.color_count << " | svg_bytes=" << bytes << '\n';
}

}  // namespace

int main() {
    const auto logo = make_logo_1024();
    const auto sprite = make_sprite_64();

    auto mono_opts = ichnos::trace::TraceOptions::from_preset(ichnos::trace::TracePreset::Logo);
    mono_opts.mode = ichnos::trace::TraceMode::Monochrome;
    run_case("logo_1024_mono", logo, mono_opts);

    auto color_opts = ichnos::trace::TraceOptions::from_preset(ichnos::trace::TracePreset::Logo);
    color_opts.mode = ichnos::trace::TraceMode::Color;
    color_opts.max_colors = 4;
    run_case("logo_1024_color", logo, color_opts);

    auto sprite_opts = ichnos::trace::TraceOptions::from_preset(ichnos::trace::TracePreset::Sprite);
    run_case("sprite_64_pixelart", sprite, sprite_opts);

    return 0;
}
