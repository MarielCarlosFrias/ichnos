#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/trace/trace.hpp"
#include "test_framework.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iterator>
#include <string>

using namespace ichnos::core;
using namespace ichnos::render;
using namespace ichnos::trace;
using ichnos::svg::write_svg;

TEST_CASE("Shared boundary of two layers is fitted identically (no seam hole)") {
    // fase-10 defect: a red square with a blue disc on top used to produce two
    // independent fits of the same circular boundary. The two anti-aliased
    // edges summed to less than full coverage, opening a faint crescent-shaped
    // hole along the seam that the 50% coverage metric reported as a ~13 px
    // boundary excursion. The fix aligns complementary rings before fitting,
    // so both layers emit the bitwise same cubics.
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (std::uint32_t y = 8; y < 56; ++y) {
        for (std::uint32_t x = 8; x < 56; ++x) {
            img.set_pixel(x, y, Color{220, 40, 40, 255});
        }
    }
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            if (dx * dx + dy * dy <= 12.0 * 12.0) {
                img.set_pixel(x, y, Color{30, 90, 220, 255});
            }
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.max_colors = 4;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto svg = write_svg(traced->document);
    REQUIRE(svg.has_value());

    std::vector<std::string> d_attrs;
    const std::string& text = *svg;
    for (std::size_t pos = 0; (pos = text.find("<path", pos)) != std::string::npos;) {
        const std::size_t dpos = text.find(" d=\"", pos);
        const std::size_t tag_end = text.find('>', pos);
        if (dpos == std::string::npos || dpos > tag_end) {
            pos = tag_end;
            continue;
        }
        const std::size_t start = dpos + 4;
        const std::size_t end = text.find('"', start);
        d_attrs.push_back(text.substr(start, end - start));
        pos = end + 1;
    }
    REQUIRE(d_attrs.size() == 2U);
    const std::string& small = d_attrs[0].size() <= d_attrs[1].size() ? d_attrs[0] : d_attrs[1];
    const std::string& large = d_attrs[0].size() <= d_attrs[1].size() ? d_attrs[1] : d_attrs[0];
    // The single-path layer (the disc) must appear verbatim inside the compound
    // path (the square with its circular hole): identical arc parametrization.
    CHECK(large.find(small) != std::string::npos);
}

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
    // The canonical SSIM (Gaussian 11x11) is edge-dominated on a 64x64 image
    // with hard colour steps: the sub-pixel contour lands exactly on the pixel
    // boundary and the anti-aliased render adds a half-blended edge pixel the
    // source does not have. IoU is the meaningful metric for this case.
    CHECK(*ssim >= 0.80);
    const QualityReport quality = evaluate_quality(orig, *rendered);
    CHECK(quality.iou >= 0.95);
    CHECK(quality.max_error_px <= 1.5);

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

// Regression: batch outputs must not collide when two inputs share a stem
// (logo.png / logo.jpeg), and trace/render must refuse to overwrite the input.
TEST_CASE("CLI batch avoids stem collisions and rejects input overwrite") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "ichnos_cli_collide";
    std::filesystem::remove_all(tmp_dir);
    const std::filesystem::path in_dir = tmp_dir / "in";
    const std::filesystem::path out_dir = tmp_dir / "out";
    std::filesystem::create_directories(in_dir);
    std::filesystem::create_directories(out_dir);

    auto img_res = ImageBuffer::create(24, 24, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 4; y < 20; ++y) {
        for (std::uint32_t x = 4; x < 20; ++x) {
            img_res->set_pixel(x, y, Color::black());
        }
    }
    const std::filesystem::path png = in_dir / "logo.png";
    REQUIRE(save_png(*img_res, png).has_value());
    // Same stem, different extension: QImageReader decodes by content, so the
    // copied bytes still trace. Both must produce distinct SVG outputs.
    std::filesystem::copy_file(png, in_dir / "logo.jpeg",
                               std::filesystem::copy_options::overwrite_existing);

    const std::string cli = ICHNOS_CLI_BIN;
    const std::string cmd_batch = "\"" + cli + "\" batch \"" + in_dir.string() + "\" -o \"" +
                                  out_dir.string() + "\" --mode mono > /dev/null 2>&1";
    CHECK(std::system(cmd_batch.c_str()) == 0);
    // Two distinct outputs: the second gets a "_2" suffix instead of clobbering.
    CHECK(std::filesystem::exists(out_dir / "logo.svg"));
    bool second_exists = std::filesystem::exists(out_dir / "logo_2.svg") ||
                         std::filesystem::exists(out_dir / "logo_3.svg");
    CHECK(second_exists);

    // trace -o pointing at the input image must be rejected (non-zero exit).
    const std::string cmd_overwrite = "\"" + cli + "\" trace \"" + png.string() + "\" -o \"" +
                                      png.string() + "\" --mode mono > /dev/null 2>&1";
    CHECK(std::system(cmd_overwrite.c_str()) != 0);

    std::filesystem::remove_all(tmp_dir);
}
TEST_CASE("CLI flags are order independent and version comes from CMake") {
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "ichnos_cli_order";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    auto img_res = ImageBuffer::create(32, 32, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 6; y < 26; ++y) {
        for (std::uint32_t x = 6; x < 26; ++x) {
            img_res->set_pixel(x, y, Color::black());
        }
    }
    const std::filesystem::path in_png = tmp_dir / "box.png";
    REQUIRE(save_png(*img_res, in_png).has_value());

    const std::string cli = ICHNOS_CLI_BIN;
    const std::filesystem::path a = tmp_dir / "a.svg";
    const std::filesystem::path b = tmp_dir / "b.svg";
    // --preset before the other flags vs after: the result must be byte identical.
    const std::string cmd_a = std::string("\"") + cli + "\" trace \"" + in_png.string() + "\" -o \"" +
                               a.string() + "\" --mode color --preset logo --colors 4 --denoise 0.1 > /dev/null";
    const std::string cmd_b = std::string("\"") + cli + "\" trace \"" + in_png.string() + "\" -o \"" +
                               b.string() + "\" --preset logo --colors 4 --mode color --denoise 0.1 > /dev/null";
    CHECK(std::system(cmd_a.c_str()) == 0);
    CHECK(std::system(cmd_b.c_str()) == 0);
    CHECK(std::filesystem::exists(a));
    CHECK(std::filesystem::exists(b));
    if (std::filesystem::exists(a) && std::filesystem::exists(b)) {
        std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
        const std::string sa((std::istreambuf_iterator<char>(fa)), std::istreambuf_iterator<char>());
        const std::string sb((std::istreambuf_iterator<char>(fb)), std::istreambuf_iterator<char>());
        CHECK(sa == sb);
    }

    const std::string cmd_ver = std::string("\"") + cli + "\" --version > /dev/null";
    CHECK(std::system(cmd_ver.c_str()) == 0);

    std::filesystem::remove_all(tmp_dir);
}

TEST_CASE("Quality report metrics: IoU, Hausdorff and canonical SSIM") {
    // Reference: white canvas with a black square; identical copy scores perfectly.
    auto ref_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(ref_res.has_value());
    ImageBuffer reference = std::move(*ref_res);
    for (std::uint32_t y = 16; y < 48; ++y) {
        for (std::uint32_t x = 16; x < 48; ++x) {
            reference.set_pixel(x, y, Color::black());
        }
    }
    ImageBuffer identical = reference;

    const QualityReport same = evaluate_quality(reference, identical);
    CHECK(same.iou == 1.0);
    CHECK(same.max_error_px == 0.0);
    CHECK(same.mean_error_px == 0.0);
    CHECK(same.ssim > 0.999);

    // Shifted by one pixel: IoU of a 32x32 square inside a 64x64 image is
    // 31*32 / (32*32 + 2*32) = 992 / 1088 ~= 0.912, and the max boundary
    // distance is exactly 1 px.
    ImageBuffer shifted = ImageBuffer::create(64, 64, Color::white()).value();
    for (std::uint32_t y = 17; y < 49; ++y) {
        for (std::uint32_t x = 17; x < 49; ++x) {
            shifted.set_pixel(x, y, Color::black());
        }
    }
    const QualityReport moved = evaluate_quality(reference, shifted);
    // 31x31 intersection over 32x32+32x32-961 pixels = 961/1087 ~= 0.884.
    CHECK(moved.iou > 0.87 && moved.iou < 0.90);
    // Chamfer diagonal steps give sqrt(2) at the corners.
    CHECK(moved.max_error_px >= 0.99 && moved.max_error_px <= 1.42);
    CHECK(moved.mean_error_px > 0.9 && moved.mean_error_px < 1.1);
    CHECK(moved.ssim > 0.5);

    // Empty render (nothing drawn): no foreground at all.
    const ImageBuffer blank = ImageBuffer::create(64, 64, Color::white()).value();
    const QualityReport empty = evaluate_quality(reference, blank);
    CHECK(empty.iou == 0.0);

    // Different sizes fall back to a neutral report (no crash).
    const QualityReport bad = evaluate_quality(
        reference, ImageBuffer::create(32, 32, Color::white()).value());
    CHECK(bad.iou == 1.0);
}

TEST_CASE("Monochrome solid disc traces without a seam hole") {
    // Fase-10/11 defect at trace level: the closing chord of the disc contour
    // crossed the neighbouring cubic, punching a hole inside the disc that the
    // legacy >32 metric hid. Center pixel must stay covered.
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            if (dx * dx + dy * dy <= 12.0 * 12.0) {
                img.set_pixel(x, y, Color::black());
            }
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto rendered = render_document(traced->document, 64, 64, Color::white());
    REQUIRE(rendered.has_value());
    const Color center = rendered->pixel(32, 32);
    CHECK(center.r < 128);
    const QualityReport quality = evaluate_quality(img, *rendered);
    // r=12 disc at the logo budget (1.2 px) cannot reach high IoU (measured
    // 0.894 under the legacy dist>32 metric, identical pre/post fitting
    // changes); the hole this test pins is caught by the center-pixel check
    // above plus max_error here. General precision is the baseline's job.
    CHECK(quality.iou >= 0.85);
    CHECK(quality.max_error_px <= 1.5);
}

TEST_CASE("Interior background-color islands are traced (eye whites)") {
    // Fase-13 defect: the border background color is discarded wholesale, so
    // interior islands of that same color (eye whites, letter counters) vanished
    // from the trace, leaving transparent holes whose boundaries sat tens of
    // pixels from the reference (mascot/image Hausdorff@50 = 64 px). Render on
    // BLACK: a surviving white island stays white; a hole shows black.
    auto img_res = ImageBuffer::create(96, 96, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    const auto disc = [&img](double cy, double cx, double r, Color c) {
        for (std::uint32_t y = 0; y < 96; ++y) {
            for (std::uint32_t x = 0; x < 96; ++x) {
                const double dx = static_cast<double>(x) - cx;
                const double dy = static_cast<double>(y) - cy;
                if (dx * dx + dy * dy <= r * r) {
                    img.set_pixel(x, y, c);
                }
            }
        }
    };
    disc(48, 48, 32, Color{239, 143, 62, 255});   // orange head
    disc(48, 48, 13, Color::white());             // white island (eye)
    disc(48, 48, 5, Color{20, 22, 25, 255});      // pupil
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.max_colors = 4;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto rendered = render_document(traced->document, 96, 96, Color::black());
    REQUIRE(rendered.has_value());
    // Ring between pupil (r=5) and island edge (r=13): must be opaque white.
    for (const auto& [dx, dy] : {std::pair{9, 0}, std::pair{-9, 0}, std::pair{0, 9}, std::pair{0, -9}}) {
        const Color px = rendered->pixel(static_cast<std::uint32_t>(48 + dx),
                                         static_cast<std::uint32_t>(48 + dy));
        CHECK(px.r > 200);
        CHECK(px.g > 200);
        CHECK(px.b > 200);
    }
    // Pupil center stays dark; head stays orange.
    CHECK(rendered->pixel(48, 48).r < 80);
    const Color head = rendered->pixel(48, 48 - 24);
    CHECK(head.r > 200);
    CHECK(head.g > 100);
    CHECK(head.b < 120);
}

TEST_CASE("CLI report skips metrics when page fit crops the document") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "ichnos_cli_fitpage_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    auto img_res = ImageBuffer::create(32, 32, Color::white());
    REQUIRE(img_res.has_value());
    for (std::uint32_t y = 6; y < 26; ++y) {
        for (std::uint32_t x = 6; x < 26; ++x) {
            img_res->set_pixel(x, y, Color::black());
        }
    }
    const std::filesystem::path in_png = tmp_dir / "box.png";
    REQUIRE(save_png(*img_res, in_png).has_value());
    const std::filesystem::path cap_fit = tmp_dir / "cap_fit.json";
    const std::filesystem::path cap_plain = tmp_dir / "cap_plain.json";

    const std::string cli = ICHNOS_CLI_BIN;
    const std::string base =
        "\"" + cli + "\" trace \"" + in_png.string() + "\" --mode mono --json";
    const std::string cmd_fit = base + " --fit-page --report -o \"" +
                                (tmp_dir / "fit.svg").string() + "\" > \"" + cap_fit.string() +
                                "\" 2>&1";
    const std::string cmd_plain = base + " --report -o \"" + (tmp_dir / "plain.svg").string() + "\" > \"" +
                                  cap_plain.string() + "\" 2>&1";
    CHECK(std::system(cmd_fit.c_str()) == 0);
    CHECK(std::system(cmd_plain.c_str()) == 0);

    const auto read = [](const std::filesystem::path& p) {
        std::ifstream f(p);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const std::string fit_out = read(cap_fit);
    const std::string plain_out = read(cap_plain);
    CHECK(fit_out.find("\"iou\"") == std::string::npos);
    CHECK(plain_out.find("\"iou\"") != std::string::npos);
    std::filesystem::remove_all(tmp_dir);
}

TEST_CASE("CLI separate-shapes and fit-page flags shape the output SVG") {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "ichnos_cli_separation_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    const auto paint = [&img_res](int x0, int y0) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img_res->set_pixel(static_cast<std::uint32_t>(x),
                                   static_cast<std::uint32_t>(y), Color::black());
            }
        }
    };
    paint(20, 20);
    paint(90, 20);
    const std::filesystem::path in_png = tmp_dir / "sheet.png";
    REQUIRE(save_png(*img_res, in_png).has_value());

    const std::string cli = ICHNOS_CLI_BIN;
    const auto run = [&cli, &in_png, &tmp_dir](const std::string& out, const std::string& extra) {
        const std::string cmd =
            "\"" + cli + "\" trace \"" + in_png.string() + "\" --mode mono " + extra +
            " -o \"" + (tmp_dir / out).string() + "\"";
        return std::system(cmd.c_str());
    };
    const auto read = [](const std::filesystem::path& p) {
        std::ifstream f(p);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const auto count_paths = [](const std::string& svg) {
        std::size_t n = 0;
        for (std::size_t i = svg.find("<path"); i != std::string::npos;
             i = svg.find("<path", i + 5)) {
            ++n;
        }
        return n;
    };

    CHECK(run("sep_on.svg", "") == 0);
    const std::string sep_on = read(tmp_dir / "sep_on.svg");
    CHECK(count_paths(sep_on) == 2);
    CHECK(sep_on.find("viewBox=\"0 0") != std::string::npos);

    CHECK(run("sep_off.svg", "--no-separate-shapes") == 0);
    CHECK(count_paths(read(tmp_dir / "sep_off.svg")) == 1);

    CHECK(run("fit.svg", "--fit-page") == 0);
    CHECK(read(tmp_dir / "fit.svg").find("viewBox=\"0 0") == std::string::npos);
    std::filesystem::remove_all(tmp_dir);
}

// Regression: validate/render reject flags that do not apply to them instead of
// silently accepting (and ignoring) trace-only flags, which hid typos.
TEST_CASE("CLI rejects flags that do not apply to validate/render") {
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "ichnos_cli_flaggate";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);
    const std::filesystem::path svg = tmp / "in.svg";
    {
        std::ofstream out(svg);
        out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">"
               "<rect width=\"5\" height=\"5\"/></svg>";
    }
    const std::string cli = ICHNOS_CLI_BIN;

    // validate accepts only --json.
    CHECK(std::system(("\"" + cli + "\" validate \"" + svg.string() + "\" --json > /dev/null 2>&1")
                          .c_str()) == 0);
    CHECK(std::system(
              ("\"" + cli + "\" validate \"" + svg.string() + "\" --mode color > /dev/null 2>&1")
                  .c_str()) != 0);

    // render accepts -o/--width/--height/--json, not trace flags.
    const std::filesystem::path png = tmp / "out.png";
    CHECK(std::system(("\"" + cli + "\" render \"" + svg.string() + "\" -o \"" + png.string() +
                            "\" --width 8 --height 8 > /dev/null 2>&1")
                          .c_str()) == 0);
    CHECK(std::system(
              ("\"" + cli + "\" render \"" + svg.string() + "\" -o \"" + png.string() +
               "\" --mode color > /dev/null 2>&1")
                  .c_str()) != 0);

    std::filesystem::remove_all(tmp);
}
