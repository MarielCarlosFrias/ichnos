#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/trace.hpp"
#include "test_framework.hpp"

#include <cstdlib>
#include <filesystem>
#include <string>

using namespace ichnos::core;
using namespace ichnos::render;
using namespace ichnos::trace;

TEST_CASE("Render document, save/load PNG round-trip, and SSIM accuracy") {
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer orig = std::move(*img_res);

    // Draw a crisp red square + blue circle
    for (std::uint32_t y = 8; y < 56; ++y) {
        for (std::uint32_t x = 8; x < 56; ++x) {
            orig.set_pixel(x, y, Color{220, 40, 40, 255});
        }
    }
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            if (dx * dx + dy * dy <= 12.0 * 12.0) {
                orig.set_pixel(x, y, Color{30, 90, 220, 255});
            }
        }
    }

    auto self_ssim = compute_ssim(orig, orig);
    REQUIRE(self_ssim.has_value());
    CHECK(ichnos::test::approx_equal(*self_ssim, 1.0, 1e-6));

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.max_colors = 4;
    auto traced = trace_image(orig, opts);
    REQUIRE(traced.has_value());

    auto rendered = render_document(traced->document, 64, 64, Color::white());
    REQUIRE(rendered.has_value());

    auto ssim = compute_ssim(orig, *rendered);
    REQUIRE(ssim.has_value());
    CHECK(*ssim >= 0.85);

    // PNG save & load round-trip
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "ichnos_render_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    const std::filesystem::path png_path = tmp_dir / "out.png";

    REQUIRE(save_png(*rendered, png_path).has_value());
    auto reloaded = load_raster_image(png_path);
    REQUIRE(reloaded.has_value());
    CHECK(reloaded->width() == 64U && reloaded->height() == 64U);

    std::filesystem::remove_all(tmp_dir);
}

TEST_CASE("CLI trace, batch, validate, and render commands") {
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "ichnos_cli_test";
    std::filesystem::remove_all(tmp_dir);
    const std::filesystem::path in_dir = tmp_dir / "in";
    const std::filesystem::path out_dir = tmp_dir / "out";
    std::filesystem::create_directories(in_dir);
    std::filesystem::create_directories(out_dir);

    auto img_res = ImageBuffer::create(32, 32, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 6; y < 26; ++y) {
        for (std::uint32_t x = 6; x < 26; ++x) {
            img_res->set_pixel(x, y, Color::black());
        }
    }
    const std::filesystem::path in_png = in_dir / "box.png";
    REQUIRE(save_png(*img_res, in_png).has_value());

    const std::string cli = ICHNOS_CLI_BIN;
    const std::filesystem::path out_svg = out_dir / "box_single.svg";
    const std::filesystem::path out_png = out_dir / "box_rendered.png";

    const std::string cmd_trace = "\"" + cli + "\" trace \"" + in_png.string() + "\" -o \"" +
                                  out_svg.string() + "\" --mode mono --json > /dev/null";
    CHECK(std::system(cmd_trace.c_str()) == 0);
    CHECK(std::filesystem::exists(out_svg));

    const std::string cmd_validate =
        "\"" + cli + "\" validate \"" + out_svg.string() + "\" --json > /dev/null";
    CHECK(std::system(cmd_validate.c_str()) == 0);

    const std::string cmd_render =
        "\"" + cli + "\" render \"" + out_svg.string() + "\" -o \"" + out_png.string() + "\" > /dev/null";
    CHECK(std::system(cmd_render.c_str()) == 0);
    CHECK(std::filesystem::exists(out_png));

    const std::string cmd_batch = "\"" + cli + "\" batch \"" + in_dir.string() + "\" -o \"" +
                                  out_dir.string() + "\" --mode sprite > /dev/null";
    CHECK(std::system(cmd_batch.c_str()) == 0);
    CHECK(std::filesystem::exists(out_dir / "box.svg"));

    std::filesystem::remove_all(tmp_dir);
}
