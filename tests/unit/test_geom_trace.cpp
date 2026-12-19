#include "centerline.hpp"
#include "ichnos/geom/geom.hpp"
#include "ichnos/geom/primitive_fit.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/components.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/trace/trace.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace ichnos::core;
using namespace ichnos::geom;
using namespace ichnos::trace;
using namespace ichnos::svg;

TEST_CASE("RDP polyline and polygon simplification") {
    const std::vector<Point> line{{0, 0}, {1, 0.05}, {2, -0.05}, {3, 0}, {4, 5}, {5, 5}};
    const auto simp = simplify_rdp(line, 0.2, false);
    REQUIRE(simp.size() == 4);
    CHECK(simp[0] == (Point{0, 0}));
    CHECK(simp[1] == (Point{3, 0}));
    CHECK(simp[2] == (Point{4, 5}));
    CHECK(simp[3] == (Point{5, 5}));

    const std::vector<Point> square{{0, 0}, {5, 0}, {10, 0}, {10, 5}, {10, 10}, {0, 10}};
    const auto simp_sq = simplify_rdp(square, 0.1, true);
    CHECK(simp_sq.size() == 4);
}

TEST_CASE("Schneider Bezier fitting on sampled circle") {
    std::vector<Point> circle;
    constexpr int kSteps = 64;
    for (int i = 0; i < kSteps; ++i) {
        const double ang = 2.0 * std::numbers::pi * static_cast<double>(i) / kSteps;
        circle.push_back({50.0 + 30.0 * std::cos(ang), 50.0 + 30.0 * std::sin(ang)});
    }

    BezierFitOptions opts;
    opts.max_error = 0.5;
    opts.corner_angle_deg = 45.0;
    auto path = fit_bezier(circle, true, opts);
    REQUIRE(path.has_value());
    CHECK(!path->empty());
    CHECK(path->node_count() < circle.size());

    // Verify every fitted segment endpoint and cubic midpoint (t=0.5) lies on the circle
    Point cur{0.0, 0.0};
    for (const auto& seg : path->segments()) {
        if (seg.command == PathCommand::MoveTo || seg.command == PathCommand::LineTo) {
            cur = seg.p1;
            CHECK(ichnos::test::approx_equal(distance(cur, {50.0, 50.0}), 30.0, 0.5));
        } else if (seg.command == PathCommand::CubicTo) {
            const Point mid{
                0.125 * cur.x + 0.375 * seg.p1.x + 0.375 * seg.p2.x + 0.125 * seg.p3.x,
                0.125 * cur.y + 0.375 * seg.p1.y + 0.375 * seg.p2.y + 0.125 * seg.p3.y,
            };
            CHECK(ichnos::test::approx_equal(distance(mid, {50.0, 50.0}), 30.0, 0.6));
            cur = seg.p3;
            CHECK(ichnos::test::approx_equal(distance(cur, {50.0, 50.0}), 30.0, 0.5));
        }
    }

    // Conservative control-point bounding box encloses [20, 80] x [20, 80]
    const Rect bb = path->bounding_box();
    CHECK(bb.x <= 20.5 && bb.right() >= 79.5);
    CHECK(bb.y <= 20.5 && bb.bottom() >= 79.5);
    CHECK(bb.width <= 85.0 && bb.height <= 85.0);
}

TEST_CASE("Monochrome trace with hole, despeckle, determinism, and cancellation") {
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);

    // Draw a black ring (outer r=22, inner r=10) centered at (32, 32)
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            const double r2 = dx * dx + dy * dy;
            if (r2 <= 22.0 * 22.0 && r2 >= 10.0 * 10.0) {
                img.set_pixel(x, y, Color::black());
            }
        }
    }
    // Add a 1-pixel noise speckle that despeckle should remove
    img.set_pixel(2, 2, Color::black());

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.min_speckle_area = 4;

    double last_progress = 0.0;
    auto res1 = trace_image(img, opts, nullptr, [&](double p) { last_progress = p; });
    REQUIRE(res1.has_value());
    CHECK(ichnos::test::approx_equal(last_progress, 1.0));
    CHECK(res1->stats.path_count == 1);
    CHECK(res1->stats.speckles_removed == 1);
    CHECK(res1->stats.node_count > 4);

    // Must contain 2 subpaths (outer ring + inner hole)
    const auto* obj = res1->document.find_object(
        std::get<GroupGeometry>(res1->document.find_object(res1->document.root_id())->geometry)
            .children.at(0));
    REQUIRE(obj != nullptr);
    const auto& path = std::get<PathData>(obj->geometry);
    int move_count = 0;
    for (const auto& seg : path.segments()) {
        if (seg.command == PathCommand::MoveTo) {
            ++move_count;
        }
    }
    CHECK(move_count == 2);

    // Determinism: byte-for-byte identical SVG output across runs
    auto res2 = trace_image(img, opts);
    REQUIRE(res2.has_value());
    auto svg1 = write_svg(res1->document);
    auto svg2 = write_svg(res2->document);
    REQUIRE(svg1.has_value() && svg2.has_value());
    CHECK(*svg1 == *svg2);

    // Cooperative cancellation
    std::atomic<bool> cancel{true};
    auto cancelled = trace_image(img, opts, &cancel);
    REQUIRE(!cancelled.has_value());
    CHECK(cancelled.error().code == ErrorCode::InvalidState);
}

TEST_CASE("Color trace with transparency, auto-colors, grouping, and determinism") {
    auto img_res = ImageBuffer::create(64, 64, Color::transparent());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);

    // Paint a 3-color logo: large red circle, medium green square, small blue circle
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            const double r2 = dx * dx + dy * dy;
            if (r2 <= 28.0 * 28.0) {
                img.set_pixel(x, y, Color{220, 40, 40, 255});
            }
            if (x >= 18 && x < 46 && y >= 18 && y < 46) {
                img.set_pixel(x, y, Color{40, 180, 60, 255});
            }
            if (r2 <= 8.0 * 8.0) {
                img.set_pixel(x, y, Color{30, 90, 220, 255});
            }
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.auto_colors = true;
    opts.max_colors = 8;
    opts.denoise_strength = 0.0;  // strong denoise would eat the small circle

    auto res1 = trace_image(img, opts);
    REQUIRE(res1.has_value());
    CHECK(res1->stats.color_count == 3);
    CHECK(res1->stats.path_count == 3);
    CHECK(res1->stats.node_count > 6);

    // Root should have 3 color groups
    const auto& root_children =
        std::get<GroupGeometry>(res1->document.find_object(res1->document.root_id())->geometry)
            .children;
    REQUIRE(root_children.size() == 3);
    for (const ObjectId gid : root_children) {
        const auto* grp = res1->document.find_object(gid);
        REQUIRE(grp != nullptr);
        CHECK(grp->is_group());
        CHECK(grp->name.starts_with("Preenchimento "));
    }

    // Determinism check: identical SVG byte-for-byte
    auto res2 = trace_image(img, opts);
    REQUIRE(res2.has_value());
    auto svg1 = write_svg(res1->document);
    auto svg2 = write_svg(res2->document);
    REQUIRE(svg1.has_value() && svg2.has_value());
    CHECK(*svg1 == *svg2);
}

TEST_CASE("PixelArt upscaled grid detection, crispEdges, Scale2x, and spritesheet splitting") {
    // Create a 4x4 sprite upscaled 4x -> 16x16
    auto img_res = ImageBuffer::create(16, 16, Color::transparent());
    REQUIRE(img_res.has_value());
    ImageBuffer sprite = std::move(*img_res);

    auto paint_block = [&](std::uint32_t gx, std::uint32_t gy, Color c) {
        for (std::uint32_t dy = 0; dy < 4; ++dy) {
            for (std::uint32_t dx = 0; dx < 4; ++dx) {
                sprite.set_pixel(gx * 4 + dx, gy * 4 + dy, c);
            }
        }
    };

    // 2x2 red block + 2x1 blue bar
    paint_block(0, 0, Color{255, 0, 0, 255});
    paint_block(1, 0, Color{255, 0, 0, 255});
    paint_block(0, 1, Color{255, 0, 0, 255});
    paint_block(1, 1, Color{255, 0, 0, 255});
    paint_block(2, 2, Color{0, 0, 255, 255});
    paint_block(3, 2, Color{0, 0, 255, 255});

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Sprite);
    auto res = trace_image(sprite, opts);
    REQUIRE(res.has_value());
    CHECK(res->stats.color_count == 2);
    // 2x2 red merges into 1 rect, 2x1 blue merges into 1 rect -> 2 rects total!
    CHECK(res->stats.path_count == 2);

    auto svg_out = write_svg(res->document);
    REQUIRE(svg_out.has_value());
    CHECK(svg_out->find("shape-rendering=\"crispEdges\"") != std::string::npos);

    // Scale2x option produces valid SVG
    opts.pixel_scale2x = true;
    auto res_s2x = trace_image(sprite, opts);
    REQUIRE(res_s2x.has_value());
    CHECK(res_s2x->stats.color_count == 2);

    // Spritesheet with 2 separated frames
    auto sheet_res = ImageBuffer::create(20, 8, Color::transparent());
    REQUIRE(sheet_res.has_value());
    ImageBuffer sheet = std::move(*sheet_res);
    // Frame 1 at (1..4, 1..4)
    for (std::uint32_t y = 1; y <= 4; ++y) {
        for (std::uint32_t x = 1; x <= 4; ++x) {
            sheet.set_pixel(x, y, Color{255, 128, 0, 255});
        }
    }
    // Frame 2 at (12..16, 2..5)
    for (std::uint32_t y = 2; y <= 5; ++y) {
        for (std::uint32_t x = 12; x <= 16; ++x) {
            sheet.set_pixel(x, y, Color{0, 200, 100, 255});
        }
    }

    auto frames = trace_spritesheet(sheet, TraceOptions::from_preset(TracePreset::Sprite));
    REQUIRE(frames.has_value());
    REQUIRE(frames->size() == 2);
    CHECK(ichnos::test::approx_equal((*frames)[0].document.width(), 4.0));
    CHECK(ichnos::test::approx_equal((*frames)[1].document.width(), 5.0));
}

TEST_CASE("Primitive detection for rectangles, circles, and corner alignment") {
    const std::vector<Point> rect_poly{{10.0, 20.0}, {60.0, 20.3}, {59.8, 70.0}, {10.2, 69.9}};
    auto rect_prim = detect_primitive(rect_poly, 1.0);
    REQUIRE(rect_prim.has_value());
    REQUIRE(std::holds_alternative<RectGeometry>(*rect_prim));
    const auto& rg = std::get<RectGeometry>(*rect_prim);
    CHECK(ichnos::test::approx_equal(rg.width, 50.0, 1.0));
    CHECK(ichnos::test::approx_equal(rg.height, 50.0, 1.0));

    std::vector<Point> circle_poly;
    for (int i = 0; i < 36; ++i) {
        const double ang = 2.0 * std::numbers::pi * static_cast<double>(i) / 36.0;
        circle_poly.push_back({50.0 + 20.0 * std::cos(ang), 50.0 + 20.0 * std::sin(ang)});
    }
    auto ell_prim = detect_primitive(circle_poly, 1.0);
    REQUIRE(ell_prim.has_value());
    REQUIRE(std::holds_alternative<EllipseGeometry>(*ell_prim));
    const auto& eg = std::get<EllipseGeometry>(*ell_prim);
    CHECK(ichnos::test::approx_equal(eg.rx, 20.0, 1.0));
    CHECK(ichnos::test::approx_equal(eg.ry, 20.0, 1.0));

    // Near-axis corner snapping
    const std::vector<Point> wobbly{{0.0, 0.0}, {40.0, 0.5}, {40.2, 40.0}};
    const auto snapped = snap_near_axis_corners(wobbly, 3.0);
    CHECK(ichnos::test::approx_equal(snapped[0].y, snapped[1].y, 1e-6));
    CHECK(ichnos::test::approx_equal(snapped[1].x, snapped[2].x, 1e-6));
}

TEST_CASE("Centerline skeletonization on thin cross stroke") {
    auto img_res = ImageBuffer::create(48, 48, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);

    // Draw a 4px-thick '+' cross
    for (std::uint32_t y = 8; y < 40; ++y) {
        for (std::uint32_t x = 22; x < 26; ++x) {
            img.set_pixel(x, y, Color::black());
        }
    }
    for (std::uint32_t y = 22; y < 26; ++y) {
        for (std::uint32_t x = 8; x < 40; ++x) {
            img.set_pixel(x, y, Color::black());
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Sketch);
    opts.mode = TraceMode::Centerline;
    opts.stroke_width = 3.0;
    auto res = trace_image(img, opts);
    REQUIRE(res.has_value());
    CHECK(res->stats.path_count == 1);
    CHECK(res->stats.node_count >= 4);

    auto svg_out = write_svg(res->document);
    REQUIRE(svg_out.has_value());
    CHECK(svg_out->find("fill=\"none\"") != std::string::npos);
    CHECK(svg_out->find("stroke-linecap=\"round\"") != std::string::npos);
}

namespace {

// Samples the path into polylines (cubics at 16 steps) and reports whether any
// two non-adjacent sampled segments intersect — the fase-10 seam hole signature
// (a cubic crossing the closing chord makes evenodd fill punch a hole).
[[nodiscard]] bool segments_cross(Point a, Point b, Point c, Point d) noexcept {
    const auto cross = [](Point u, Point v) noexcept { return u.x * v.y - u.y * v.x; };
    const Point r{b.x - a.x, b.y - a.y};
    const Point s{d.x - c.x, d.y - c.y};
    const double denom = cross(r, s);
    if (std::abs(denom) < 1e-12) {
        return false;
    }
    const Point qp{c.x - a.x, c.y - a.y};
    const double t = cross(qp, s) / denom;
    const double u = cross(qp, r) / denom;
    return t > 1e-9 && t < 1.0 - 1e-9 && u > 1e-9 && u < 1.0 - 1e-9;
}

[[nodiscard]] bool path_self_intersects(const PathData& path) {
    std::vector<Point> pts;
    Point cur{0.0, 0.0};
    for (const auto& seg : path.segments()) {
        if (seg.command == PathCommand::MoveTo) {
            cur = seg.p1;
            pts.push_back(cur);
        } else if (seg.command == PathCommand::LineTo) {
            pts.push_back(seg.p1);
            cur = seg.p1;
        } else if (seg.command == PathCommand::CubicTo) {
            for (int i = 1; i <= 16; ++i) {
                const double t = i / 16.0;
                const double u = 1.0 - t;
                pts.push_back({u * u * u * cur.x + 3.0 * u * u * t * seg.p1.x +
                                   3.0 * u * t * t * seg.p2.x + t * t * t * seg.p3.x,
                               u * u * u * cur.y + 3.0 * u * u * t * seg.p1.y +
                                   3.0 * u * t * t * seg.p2.y + t * t * t * seg.p3.y});
            }
            cur = seg.p3;
        }
    }
    if (pts.size() < 4) {
        return false;
    }
    const std::size_t n = pts.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) {
                continue;  // adjacent through the closing point
            }
            if (segments_cross(pts[i], pts[(i + 1) % n], pts[j], pts[(j + 1) % n])) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool corner_is_segment_endpoint(const PathData& path, Point corner) {
    // A preserved corner is the endpoint of a DRAWN segment. The initial
    // MoveTo does not count: today the seam corner is only ever the MoveTo,
    // with the closing segment arriving from the wrong direction.
    for (const auto& seg : path.segments()) {
        // LineTo stores its endpoint in p1; CubicTo stores it in p3.
        const bool is_end = seg.command == PathCommand::LineTo
                                ? (ichnos::test::approx_equal(seg.p1.x, corner.x, 1e-6) &&
                                   ichnos::test::approx_equal(seg.p1.y, corner.y, 1e-6))
                                : seg.command == PathCommand::CubicTo &&
                                      ichnos::test::approx_equal(seg.p3.x, corner.x, 1e-6) &&
                                      ichnos::test::approx_equal(seg.p3.y, corner.y, 1e-6);
        if (is_end) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("Closed contour corner at index 0 is preserved") {
    // Genuine sharp corner AT the seam position (index 0): the fase-11
    // cursor_surrogate failure mode. Corner detection never evaluates
    // index 0 today, so the corner is smoothed over.
    const std::vector<Point> poly{{30.0, 10.0}, {44.0, 22.0}, {42.0, 40.0},
                                  {24.0, 40.0}, {18.0, 26.0}, {20.0, 18.0}};
    BezierFitOptions opts;
    opts.max_error = 0.5;
    opts.corner_angle_deg = 55.0;
    auto path = fit_bezier(poly, true, opts);
    REQUIRE(path.has_value());
    CHECK(corner_is_segment_endpoint(*path, {30.0, 10.0}));
}

TEST_CASE("Short run with genuine corner is not merged away") {
    // Circle with one sharp spike: the spike forms a short run between two
    // corners. Merging it into a neighbour cubic would deviate far beyond
    // max_error at the spike point, so the measured merge must refuse.
    std::vector<Point> ring;
    for (int i = 0; i < 24; ++i) {
        const double a = 2.0 * std::numbers::pi * static_cast<double>(i) / 24.0;
        ring.push_back({40.0 + 20.0 * std::cos(a), 40.0 + 20.0 * std::sin(a)});
    }
    ring[6] = {40.0, 90.0};  // outward spike at bottom (was (40,60)); simple polygon
    BezierFitOptions opts;
    opts.max_error = 0.5;
    opts.corner_angle_deg = 55.0;
    auto path = fit_bezier(ring, true, opts);
    REQUIRE(path.has_value());
    CHECK(corner_is_segment_endpoint(*path, {40.0, 90.0}));
    // The long arc run after the spike crosses the closing chord in both its
    // plain and alpha-min fits, so the guard's split fallback fires here:
    // its midpoint junction must not loop (tangent sign convention), and no
    // run may cross the spike lines emitted earlier (full-history guard).
    CHECK(!path_self_intersects(*path));
}

TEST_CASE("Near-collinear short run merges within tolerance") {
    // Top edge carries a tiny 2-point step (corners at B and C by angle) whose
    // deviation from a smooth cubic stays within a generous max_error: the
    // measured merge absorbs it, so neither B nor C needs to be an endpoint
    // forced by angle alone — but the fitted path must pass near both.
    const std::vector<Point> ring{{10.0, 10.0}, {20.0, 10.02}, {30.0, 10.05}, {40.0, 10.05},
                                  {50.0, 10.05}, {50.15, 10.6}, {60.0, 10.2}, {70.0, 10.05},
                                  {90.0, 10.0}, {90.0, 50.0}, {10.0, 50.0}};
    BezierFitOptions opts;
    opts.max_error = 1.5;
    opts.corner_angle_deg = 55.0;
    auto path = fit_bezier(ring, true, opts);
    REQUIRE(path.has_value());
    const auto min_dist_to_path = [&path](Point p) {
        double best = 1e18;
        Point cur{0.0, 0.0};
        for (const auto& seg : path->segments()) {
            if (seg.command == PathCommand::MoveTo) {
                cur = seg.p1;
            } else if (seg.command == PathCommand::LineTo) {
                best = std::min(best, distance(p, seg.p1));
                cur = seg.p1;
            } else if (seg.command == PathCommand::CubicTo) {
                for (int i = 0; i <= 16; ++i) {
                    const double t = i / 16.0;
                    const double u = 1.0 - t;
                    const Point q{u * u * u * cur.x + 3.0 * u * u * t * seg.p1.x +
                                      3.0 * u * t * t * seg.p2.x + t * t * t * seg.p3.x,
                                  u * u * u * cur.y + 3.0 * u * u * t * seg.p1.y +
                                      3.0 * u * t * t * seg.p2.y + t * t * t * seg.p3.y};
                    best = std::min(best, distance(p, q));
                }
                cur = seg.p3;
            }
        }
        return best;
    };
    CHECK(min_dist_to_path({50.0, 10.05}) <= 1.5);
    CHECK(min_dist_to_path({50.15, 10.6}) <= 1.5);
    // Merged: the step corner B(50,10.05) is not a drawn endpoint.
    CHECK(!corner_is_segment_endpoint(*path, {50.0, 10.05}));
}

TEST_CASE("Noisy circle fit stays within radial tolerance") {
    // Deterministic +/-0.4 px radial jitter (fixed LCG, platform-independent).
    // 1-step endpoint tangents inject this jitter into control points; the
    // widened 3-point secant averages it out. Pre-change node count recorded
    // at introduction: see CHECK bound below (must not exceed it).
    std::vector<Point> circle;
    std::uint32_t state = 12345;
    for (int i = 0; i < 64; ++i) {
        state = state * 1664525U + 1013904223U;
        const double jitter = (static_cast<double>((state >> 16U) & 0xFFU) / 255.0 - 0.5) * 0.8;
        const double a = 2.0 * std::numbers::pi * static_cast<double>(i) / 64.0;
        const double r = 30.0 + jitter;
        circle.push_back({50.0 + r * std::cos(a), 50.0 + r * std::sin(a)});
    }
    BezierFitOptions opts;
    opts.max_error = 0.5;
    auto path = fit_bezier(circle, true, opts);
    REQUIRE(path.has_value());
    CHECK(path->node_count() <= 24);
    Point cur{0.0, 0.0};
    for (const auto& seg : path->segments()) {
        if (seg.command == PathCommand::MoveTo) {
            cur = seg.p1;
        } else if (seg.command == PathCommand::LineTo) {
            CHECK(ichnos::test::approx_equal(distance(seg.p1, {50.0, 50.0}), 30.0, 0.9));
            cur = seg.p1;
        } else if (seg.command == PathCommand::CubicTo) {
            for (const double t : {0.25, 0.5, 0.75}) {
                const double u = 1.0 - t;
                const Point q{u * u * u * cur.x + 3.0 * u * u * t * seg.p1.x +
                                  3.0 * u * t * t * seg.p2.x + t * t * t * seg.p3.x,
                              u * u * u * cur.y + 3.0 * u * u * t * seg.p1.y +
                                  3.0 * u * t * t * seg.p2.y + t * t * t * seg.p3.y};
                CHECK(ichnos::test::approx_equal(distance(q, {50.0, 50.0}), 30.0, 0.9));
            }
            cur = seg.p3;
        }
    }
}

void collect_paths(const Document& doc, ObjectId id, std::vector<PathData>& out) {
    const SceneObject* obj = doc.find_object(id);
    if (obj == nullptr) {
        return;
    }
    if (const auto* path = std::get_if<PathData>(&obj->geometry)) {
        out.push_back(*path);
    }
    if (const auto* grp = std::get_if<GroupGeometry>(&obj->geometry)) {
        for (const ObjectId child : grp->children) {
            collect_paths(doc, child, out);
        }
    }
}

[[nodiscard]] std::vector<PathData> all_document_paths(const Document& doc) {
    std::vector<PathData> out;
    collect_paths(doc, doc.root_id(), out);
    return out;
}

TEST_CASE("Clean disc traces as a 4-cubic ellipse primitive") {
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const double dx = static_cast<double>(x) - 32.0;
            const double dy = static_cast<double>(y) - 32.0;
            if (dx * dx + dy * dy <= 18.0 * 18.0) {
                img.set_pixel(x, y, Color::black());
            }
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto paths = all_document_paths(traced->document);
    REQUIRE(paths.size() == 1);
    std::size_t cubics = 0;
    std::size_t lines = 0;
    for (const auto& seg : paths[0].segments()) {
        if (seg.command == PathCommand::CubicTo) {
            ++cubics;
        } else if (seg.command == PathCommand::LineTo) {
            ++lines;
        }
    }
    CHECK(cubics == 4);
    CHECK(lines == 0);
}

TEST_CASE("Clean rectangle traces as a 4-line rect primitive") {
    auto img_res = ImageBuffer::create(64, 64, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (std::uint32_t y = 12; y < 52; ++y) {
        for (std::uint32_t x = 12; x < 52; ++x) {
            img.set_pixel(x, y, Color::black());
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto paths = all_document_paths(traced->document);
    REQUIRE(paths.size() == 1);
    std::size_t cubics = 0;
    std::size_t lines = 0;
    for (const auto& seg : paths[0].segments()) {
        if (seg.command == PathCommand::CubicTo) {
            ++cubics;
        } else if (seg.command == PathCommand::LineTo) {
            ++lines;
        }
    }
    // MoveTo + 3 LineTo + Close (the 4th edge is the closing segment).
    CHECK(lines == 3);
    CHECK(cubics == 0);
}

TEST_CASE("Primitive disc is identical across shared layer boundary") {
    // Fase-10 image: red square with blue disc. Canonical primitive emission
    // must produce the same 4 cubics in the disc layer and inside the
    // square's compound path (hole), bitwise.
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
            if (dx * dx + dy * dy <= 18.0 * 18.0) {
                img.set_pixel(x, y, Color{30, 90, 220, 255});
            }
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.max_colors = 4;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto paths = all_document_paths(traced->document);
    REQUIRE(paths.size() == 2);
    const PathData* disc = nullptr;
    const PathData* square = nullptr;
    for (const auto& p : paths) {
        std::size_t cubics = 0;
        for (const auto& seg : p.segments()) {
            if (seg.command == PathCommand::CubicTo) {
                ++cubics;
            }
        }
        if (cubics == 4 && p.segments().size() == 6) {
            disc = &p;
        } else {
            square = &p;
        }
    }
    REQUIRE(disc != nullptr);
    REQUIRE(square != nullptr);
    // The disc's cubic sequence (incl. its MoveTo start) appears verbatim in
    // the square's compound path.
    const auto& dsegs = disc->segments();
    const auto& ssegs = square->segments();
    bool found = false;
    for (std::size_t i = 0; i + dsegs.size() <= ssegs.size() && !found; ++i) {
        found = true;
        for (std::size_t k = 0; k < dsegs.size(); ++k) {
            if (!(ssegs[i + k] == dsegs[k])) {
                found = false;
                break;
            }
        }
    }
    CHECK(found);
}

TEST_CASE("Tiny square traces without primitive misfire") {
    auto img_res = ImageBuffer::create(16, 16, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (std::uint32_t y = 6; y < 9; ++y) {
        for (std::uint32_t x = 6; x < 9; ++x) {
            img.set_pixel(x, y, Color::black());
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    CHECK(traced->stats.path_count >= 1);
}

TEST_CASE("Closed circle fit has no self-intersection across budgets") {
    std::vector<Point> circle;
    for (int i = 0; i < 64; ++i) {
        const double a = 2.0 * std::numbers::pi * static_cast<double>(i) / 64.0;
        circle.push_back({32.0 + 12.0 * std::cos(a), 32.0 + 12.0 * std::sin(a)});
    }
    for (const double me : {0.1, 0.3, 0.6, 1.0, 1.2}) {
        BezierFitOptions opts;
        opts.max_error = me;
        auto path = fit_bezier(circle, true, opts);
        REQUIRE(path.has_value());
        CHECK(!path_self_intersects(*path));
    }
}

TEST_CASE("Sprite preset combined with color mode keeps sane fit tolerances") {
    // The Sprite preset belongs to PixelArt, but the mode combo (GUI) and CLI
    // allow pairing it with Color mode. It must not leak degenerate zero fit
    // tolerances into that combination: budget 0 made every fit fall through
    // to the fallback ladder and produced wild curves (Hausdorff ~38 px).
    constexpr std::uint32_t W = 160;
    constexpr std::uint32_t H = 120;
    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    constexpr double cx = 80.0;
    constexpr double cy = 60.0;
    constexpr double rx = 60.0;
    constexpr double ry = 40.0;
    std::uint32_t state = 24680U;
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const double nx = (static_cast<double>(x) - cx) / rx;
            const double ny = (static_cast<double>(y) - cy) / ry;
            const double d = nx * nx + ny * ny;
            if (d > 1.25) {
                continue;
            }
            if (std::abs(d - 1.0) < 0.25) {
                // JPEG-like gray fringe straddling mid-luminance.
                state = state * 1664525U + 1013904223U;
                const uint8_t l = static_cast<uint8_t>(
                    100.0 + (static_cast<double>((state >> 16U) & 0xFFU) / 255.0) * 60.0);
                img.set_pixel(x, y, Color{l, l, l, 255});
            } else if (d < 1.0) {
                img.set_pixel(x, y, Color{20, 20, 20, 255});
            }
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Sprite);
    opts.mode = TraceMode::Color;
    opts.auto_colors = false;
    opts.max_colors = 8;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());
    const auto quality = evaluate_quality(img, *ren_res);
    CHECK(quality.iou >= 0.8);
    // Degenerate zero tolerances over-segment every loop instead of
    // simplifying: measured 807 nodes with the preset fix vs 1462 with the
    // zeroed tolerances leaking in.
    CHECK(traced->stats.node_count <= 1200);
}

TEST_CASE("Traced thin ring keeps every curve within budget of the contour") {
    // Thin stadium outline (outer ellipse filled, inner ellipse punched out),
    // the geometry class of the USB-icon hole whose fit produced sideways
    // bulges: a run spanning edge plus tight cap let a cubic interpolate the
    // contour vertices while bowing ~3 px outside the polyline between them,
    // and the fallback ranking compared early-exit lower bounds. With the
    // curve-to-polyline error metric and exact fallback deviation this stays
    // inside the Logo preset budget (1.2 px) plus quantisation slack.
    constexpr std::uint32_t W = 240;
    constexpr std::uint32_t H = 120;
    constexpr double cx = 120.0;
    constexpr double cy = 60.0;
    constexpr double rx = 80.0;
    constexpr double ry = 15.0;
    constexpr double thickness = 4.0;

    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const double nx = (static_cast<double>(x) - cx) / rx;
            const double ny = (static_cast<double>(y) - cy) / ry;
            if (nx * nx + ny * ny > 1.0) {
                continue;
            }
            const double ix = (static_cast<double>(x) - cx) / (rx - thickness);
            const double iy = (static_cast<double>(y) - cy) / (ry - thickness);
            img.set_pixel(x, y, ix * ix + iy * iy <= 1.0 ? Color::white()
                                                         : Color{20, 20, 20, 255});
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());
    REQUIRE(ren_res->width() == W);
    REQUIRE(ren_res->height() == H);

    // Boundary pixels of the original silhouette.
    std::vector<Point> boundary;
    const auto is_dark = [&img](std::uint32_t x, std::uint32_t y) {
        const auto c = img.pixel(x, y);
        return (0.299 * c.r + 0.587 * c.g + 0.114 * c.b) / 255.0 < 0.5;
    };
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            if (!is_dark(x, y)) {
                continue;
            }
            const bool edge = (x == 0 || !is_dark(x - 1, y)) ||
                              (x + 1 >= W || !is_dark(x + 1, y)) ||
                              (y == 0 || !is_dark(x, y - 1)) ||
                              (y + 1 >= H || !is_dark(x, y + 1));
            if (edge) {
                boundary.push_back({static_cast<double>(x), static_cast<double>(y)});
            }
        }
    }
    REQUIRE(boundary.size() > 100);

    // Every cubic of the traced document must stay close to that boundary
    // between samples, not just at the contour vertices. Pre-fix this ring
    // bulged 3.16 px; post-fix it measures ~1.44 px.
    const auto dist_to_boundary = [&boundary](Point p) {
        double best = 1e18;
        for (const Point& b : boundary) {
            const double dx = p.x - b.x;
            const double dy = p.y - b.y;
            best = std::min(best, dx * dx + dy * dy);
        }
        return std::sqrt(best);
    };
    double worst = 0.0;
    for (const auto& path : all_document_paths(traced->document)) {
        Point cur{0.0, 0.0};
        for (const auto& seg : path.segments()) {
            if (seg.command == PathCommand::MoveTo) {
                cur = seg.p1;
            } else if (seg.command == PathCommand::LineTo) {
                cur = seg.p1;
            } else if (seg.command == PathCommand::CubicTo) {
                for (int i = 0; i <= 32; ++i) {
                    const double t = i / 32.0;
                    const double u = 1.0 - t;
                    const Point q{u * u * u * cur.x + 3.0 * u * u * t * seg.p1.x +
                                      3.0 * u * t * t * seg.p2.x + t * t * t * seg.p3.x,
                                  u * u * u * cur.y + 3.0 * u * u * t * seg.p1.y +
                                      3.0 * u * t * t * seg.p2.y + t * t * t * seg.p3.y};
                    worst = std::max(worst, dist_to_boundary(q));
                }
                cur = seg.p3;
            }
        }
    }
    REQUIRE(worst > 0.0);
    CHECK(worst <= 2.0);
}

TEST_CASE("Monochrome sheet separates connected components into objects") {
    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (int x = 20; x < 50; ++x) {
        for (int y = 20; y < 50; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::black());
        }
    }
    for (int x = 90; x < 120; ++x) {
        for (int y = 20; y < 50; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::black());
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto* root = traced->document.find_object(traced->document.root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 2);
    const auto* first = traced->document.find_object(children[0]);
    const auto* second = traced->document.find_object(children[1]);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(first->name == "Forma 1");
    CHECK(second->name == "Forma 2");
    CHECK(std::holds_alternative<Color>(first->style.fill));
    CHECK(std::get<Color>(first->style.fill) == Color::black());
    CHECK(first->style.fill_rule == FillRule::EvenOdd);
}

TEST_CASE("Touching blobs merge into one object (raster connectivity)") {
    // Adjacent pixel columns form a single connected region: like potrace,
    // shapes that touch are one shape, not two objects.
    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (int x = 50; x < 110; ++x) {
        for (int y = 20; y < 50; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::black());
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto* root = traced->document.find_object(traced->document.root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 1);
    const auto* only = traced->document.find_object(children[0]);
    REQUIRE(only != nullptr);
    CHECK(only->name == "Contorno");
}

TEST_CASE("Hole loop never becomes its own object") {
    auto img_res = ImageBuffer::create(140, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    for (int x = 40; x < 100; ++x) {
        for (int y = 20; y < 60; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::black());
        }
    }
    for (int x = 55; x < 85; ++x) {
        for (int y = 32; y < 48; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::white());
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto* root = traced->document.find_object(traced->document.root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 1);
    const auto* obj = traced->document.find_object(children[0]);
    REQUIRE(obj != nullptr);
    const auto& path = std::get<PathData>(obj->geometry);
    std::size_t moves = 0;
    for (const auto& seg : path.segments()) {
        if (seg.command == PathCommand::MoveTo) {
            ++moves;
        }
    }
    CHECK(moves == 2);
}

TEST_CASE("Reading order names components top-to-bottom, left-to-right") {
    auto img_res = ImageBuffer::create(160, 110, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer img = std::move(*img_res);
    const auto paint = [&img](int x0, int y0) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                              Color::black());
            }
        }
    };
    paint(20, 15);   // top-left    -> Forma 1
    paint(90, 15);   // top-right   -> Forma 2
    paint(20, 70);   // bottom-left -> Forma 3
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto* root = traced->document.find_object(traced->document.root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 3);
    const char* expected[] = {"Forma 1", "Forma 2", "Forma 3"};
    for (std::size_t i = 0; i < children.size(); ++i) {
        const auto* obj = traced->document.find_object(children[i]);
        REQUIRE(obj != nullptr);
        CHECK(obj->name == expected[i]);
    }
}

TEST_CASE("Thin outline contours trace within budget") {
    // 3 px rectangular outline with a 3 px notch bump: the preset's rdp 0.75
    // erases the bump before fitting, so the traced silhouette misses it by
    // ~3 px; thin components need tighter tolerances to keep small features.
    constexpr std::uint32_t W = 200;
    constexpr std::uint32_t H = 120;
    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    const auto paint = [&img](int x0, int x1, int y0, int y1) {
        for (int x = x0; x < x1; ++x) {
            for (int y = y0; y < y1; ++y) {
                img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                              Color{20, 20, 20, 255});
            }
        }
    };
    paint(60, 140, 40, 80);   // outer
    for (int x = 63; x < 137; ++x) {
        for (int y = 43; y < 77; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::white());
        }
    }
    paint(96, 101, 37, 40);   // 3 px bump sticking out of the top edge

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());

    std::vector<Point> boundary;
    const auto is_dark = [&img](std::uint32_t x, std::uint32_t y) {
        const auto c = img.pixel(x, y);
        return (0.299 * c.r + 0.587 * c.g + 0.114 * c.b) / 255.0 < 0.5;
    };
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            if (!is_dark(x, y)) {
                continue;
            }
            const bool edge = (x == 0 || !is_dark(x - 1, y)) ||
                              (x + 1 >= W || !is_dark(x + 1, y)) ||
                              (y == 0 || !is_dark(x, y - 1)) ||
                              (y + 1 >= H || !is_dark(x, y + 1));
            if (edge) {
                boundary.push_back({static_cast<double>(x), static_cast<double>(y)});
            }
        }
    }
    REQUIRE(boundary.size() > 100);

    const auto dist_to_boundary = [&boundary](Point p) {
        double best = 1e18;
        for (const Point& b : boundary) {
            const double dx = p.x - b.x;
            const double dy = p.y - b.y;
            best = std::min(best, dx * dx + dy * dy);
        }
        return std::sqrt(best);
    };
    double worst = 0.0;
    for (const auto& path : all_document_paths(traced->document)) {
        Point cur{0.0, 0.0};
        for (const auto& seg : path.segments()) {
            if (seg.command == PathCommand::MoveTo) {
                cur = seg.p1;
            } else if (seg.command == PathCommand::LineTo) {
                for (int i = 0; i <= 8; ++i) {
                    const double t = i / 8.0;
                    const Point q{cur.x + (seg.p1.x - cur.x) * t,
                                  cur.y + (seg.p1.y - cur.y) * t};
                    worst = std::max(worst, dist_to_boundary(q));
                }
                cur = seg.p1;
            } else if (seg.command == PathCommand::CubicTo) {
                for (int i = 0; i <= 32; ++i) {
                    const double t = i / 32.0;
                    const double u = 1.0 - t;
                    const Point q{u * u * u * cur.x + 3.0 * u * u * t * seg.p1.x +
                                      3.0 * u * t * t * seg.p2.x + t * t * t * seg.p3.x,
                                  u * u * u * cur.y + 3.0 * u * u * t * seg.p1.y +
                                      3.0 * u * t * t * seg.p2.y + t * t * t * seg.p3.y};
                    worst = std::max(worst, dist_to_boundary(q));
                }
                cur = seg.p3;
            }
        }
    }
    REQUIRE(worst > 0.0);
    std::printf("[test] thin-outline worst = %.3f nodes = %zu\n", worst,
                traced->stats.node_count);
    CHECK(worst <= 2.0);
    CHECK(traced->stats.node_count < 200);
}

TEST_CASE("loop components group holes under their outer loop") {
    const std::vector<std::vector<Point>> loops = {
        {{0.0, 0.0}, {40.0, 0.0}, {40.0, 40.0}, {0.0, 40.0}},
        {{10.0, 10.0}, {20.0, 10.0}, {20.0, 20.0}, {10.0, 20.0}},
        {{60.0, 0.0}, {80.0, 0.0}, {80.0, 20.0}, {60.0, 20.0}},
    };
    const auto comps = split_loops_into_components(loops);
    REQUIRE(comps.size() == 2);
    CHECK(comps[0].loops.size() == 2);  // outer + its hole
    CHECK(comps[1].loops.size() == 1);  // isolated square
    CHECK(ichnos::test::approx_equal(comps[0].bounds.width, 40.0, 1e-9));
    CHECK(ichnos::test::approx_equal(estimated_stroke_thickness(comps[0]),
                                      (1600.0 - 100.0) / 160.0, 1e-6));
    CHECK(std::isinf(estimated_stroke_thickness(comps[1])));
}

TEST_CASE("reading order sorts rows top-to-bottom then left-to-right") {
    std::vector<LoopComponent> comps(3);
    comps[0].bounds = Rect{60.0, 60.0, 20.0, 20.0};  // bottom-right
    comps[1].bounds = Rect{60.0, 0.0, 20.0, 20.0};   // top-right
    comps[2].bounds = Rect{0.0, 0.0, 20.0, 20.0};    // top-left
    const auto sorted = sort_reading_order(std::move(comps));
    REQUIRE(sorted.size() == 3);
    CHECK(sorted[0].bounds.x == 0.0);
    CHECK(sorted[1].bounds.x == 60.0);
    CHECK(sorted[1].bounds.y == 0.0);
    CHECK(sorted[2].bounds.y == 60.0);
}

TEST_CASE("Color mode separates components inside color folders") {
    auto img_res = ImageBuffer::create(120, 120, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    const auto paint = [&img](int x0, int y0, const Color& c) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), c);
            }
        }
    };
    const Color red{220, 40, 40, 255};
    const Color blue{30, 90, 220, 255};
    paint(10, 10, red);
    paint(70, 10, red);
    paint(10, 70, blue);

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.auto_colors = false;
    opts.max_colors = 4;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto* root = traced->document.find_object(traced->document.root_id());
    REQUIRE(root != nullptr);
    const auto& children = std::get<GroupGeometry>(root->geometry).children;
    REQUIRE(children.size() == 2);

    const SceneObject* red_grp = nullptr;
    const SceneObject* blue_grp = nullptr;
    for (const ObjectId gid : children) {
        const auto* grp = traced->document.find_object(gid);
        REQUIRE(grp != nullptr);
        const auto& kids = std::get<GroupGeometry>(grp->geometry).children;
        REQUIRE(!kids.empty());
        const auto* first = traced->document.find_object(kids.front());
        REQUIRE(first != nullptr);
        if (std::holds_alternative<Color>(first->style.fill) &&
            std::get<Color>(first->style.fill) == red) {
            red_grp = grp;
        } else {
            blue_grp = grp;
        }
    }
    REQUIRE(red_grp != nullptr);
    REQUIRE(blue_grp != nullptr);
    const auto& red_kids = std::get<GroupGeometry>(red_grp->geometry).children;
    const auto& blue_kids = std::get<GroupGeometry>(blue_grp->geometry).children;
    REQUIRE(red_kids.size() == 2);
    REQUIRE(blue_kids.size() == 1);
    const auto* red_a = traced->document.find_object(red_kids[0]);
    const auto* red_b = traced->document.find_object(red_kids[1]);
    REQUIRE(red_a != nullptr);
    REQUIRE(red_b != nullptr);
    CHECK(red_a->name == "Forma 1");
    CHECK(red_b->name == "Forma 2");
    const auto* blue_a = traced->document.find_object(blue_kids[0]);
    REQUIRE(blue_a != nullptr);
    CHECK(blue_a->name.starts_with("camada "));

    // Review Focus 4: the node budget is strict in both modes — a component
    // that does not fit is dropped whole, so the total never exceeds it.
    TraceOptions tight = opts;
    tight.max_nodes = 12;
    const auto bounded = trace_image(img, tight);
    REQUIRE(bounded.has_value());
    CHECK(bounded->stats.node_count <= static_cast<std::size_t>(tight.max_nodes));
}

TEST_CASE("fit_page_to_content crops the viewBox to content with 16px margin") {
    auto img_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    const auto paint = [&img](int x0, int y0) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                              Color::black());
            }
        }
    };
    paint(20, 20);
    paint(90, 20);

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    opts.fit_page_to_content = true;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    const auto& doc = traced->document;
    const auto* root = doc.find_object(doc.root_id());
    REQUIRE(root != nullptr);
    Rect union_b{};
    bool first = true;
    for (const ObjectId child : std::get<GroupGeometry>(root->geometry).children) {
        const Rect b = doc.object_bounds(child);
        if (first) {
            union_b = b;
            first = false;
        } else {
            const double x0 = std::min(union_b.x, b.x);
            const double y0 = std::min(union_b.y, b.y);
            union_b = Rect{x0, y0, std::max(union_b.right(), b.right()) - x0,
                           std::max(union_b.bottom(), b.bottom()) - y0};
        }
    }
    CHECK(ichnos::test::approx_equal(doc.width(), union_b.width + 32.0, 1e-6));
    CHECK(ichnos::test::approx_equal(doc.height(), union_b.height + 32.0, 1e-6));
    const auto vb = doc.view_box();
    CHECK(ichnos::test::approx_equal(vb.min_x, union_b.x - 16.0, 1e-6));
    CHECK(ichnos::test::approx_equal(vb.min_y, union_b.y - 16.0, 1e-6));
    CHECK(ichnos::test::approx_equal(vb.width, union_b.width + 32.0, 1e-6));
    CHECK(ichnos::test::approx_equal(vb.height, union_b.height + 32.0, 1e-6));
    CHECK(doc.width() < 160.0);  // crop follows content, not the source page
    const auto s1 = write_svg(doc);
    const auto s2 = write_svg(doc);
    REQUIRE(s1.has_value());
    REQUIRE(s2.has_value());
    CHECK(*s1 == *s2);  // determinism under crop
}

TEST_CASE("monochrome budget emits components whole or not at all") {
    // A ring whose hole loop cannot fit the budget must not be emitted with
    // the hole skipped (silent filled disk): the component is all-or-nothing,
    // like the color path.
    auto img_res = ImageBuffer::create(140, 80, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    for (int x = 40; x < 100; ++x) {
        for (int y = 20; y < 60; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::black());
        }
    }
    for (int x = 55; x < 85; ++x) {
        for (int y = 32; y < 48; ++y) {
            img.set_pixel(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                          Color::white());
        }
    }
    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    opts.max_nodes = 4;
    const auto tight = trace_image(img, opts);
    REQUIRE(tight.has_value());
    const auto* root = tight->document.find_object(tight->document.root_id());
    REQUIRE(root != nullptr);
    CHECK(std::get<GroupGeometry>(root->geometry).children.size() == 0);
    CHECK(tight->stats.node_count <= 4);

    // Two blobs at a budget that fits one component: the second is dropped
    // whole, never partially emitted.
    auto img2_res = ImageBuffer::create(160, 80, Color::white());
    REQUIRE(img2_res.has_value());
    ImageBuffer& img2 = *img2_res;
    const auto paint = [&img2](int x0, int y0) {
        for (int x = x0; x < x0 + 30; ++x) {
            for (int y = y0; y < y0 + 30; ++y) {
                img2.set_pixel(static_cast<std::uint32_t>(x),
                               static_cast<std::uint32_t>(y), Color::black());
            }
        }
    };
    paint(20, 20);
    paint(90, 20);
    TraceOptions opts2 = TraceOptions::from_preset(TracePreset::Logo);
    opts2.mode = TraceMode::Monochrome;
    opts2.max_nodes = 6;
    const auto bounded = trace_image(img2, opts2);
    REQUIRE(bounded.has_value());
    const auto* root2 = bounded->document.find_object(bounded->document.root_id());
    REQUIRE(root2 != nullptr);
    CHECK(std::get<GroupGeometry>(root2->geometry).children.size() == 1);
    CHECK(bounded->stats.node_count <= 6);
}

TEST_CASE("Near-black ink shades trace as one colour layer with holes intact") {
    // A B&W line-art icon whose "black" is spread over several near-black
    // shades (#0b0b0b / #161616 / #1f1f1f - what a denoise pass leaves behind)
    // used to quantize into three separate dark layers: no single layer then
    // held a complete shape, so the ring's hole vanished and every edge was
    // drawn 2-3 times (IoU 0.63). The perceptual palette must merge them into
    // one ink layer, and the hole must survive as an interior white island.
    constexpr std::uint32_t W = 160;
    constexpr std::uint32_t H = 120;
    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    const auto shade_for = [](std::uint32_t x, std::uint32_t y) {
        // Three visually identical near-blacks, switched per pixel-block.
        const std::uint32_t block = (x / 7U) + (y / 7U);
        switch (block % 3U) {
            case 0U: return Color{0x0b, 0x0b, 0x0b, 255};
            case 1U: return Color{0x16, 0x16, 0x16, 255};
            default: return Color{0x1f, 0x1f, 0x1f, 255};
        }
    };
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            // Ring: outer 80x90 box, inner hole 56x66 box.
            const bool in_outer = x >= 40 && x < 120 && y >= 15 && y < 105;
            const bool in_inner = x >= 52 && x < 108 && y >= 27 && y < 93;
            if (in_outer && !in_inner) {
                img.set_pixel(x, y, shade_for(x, y));
            }
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Color;
    opts.auto_colors = false;
    opts.max_colors = 8;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    // One ink layer plus the white background/islands: never three darks.
    CHECK(traced->stats.color_count <= 2);

    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());
    const auto quality = evaluate_quality(img, *ren_res);
    CHECK(quality.iou >= 0.90);

    // The hole must stay white: no dark pixel inside the inner box.
    bool hole_clean = true;
    for (std::uint32_t y = 30; y < 90; ++y) {
        for (std::uint32_t x = 56; x < 104; ++x) {
            const auto px = ren_res->pixel(x, y);
            if (px.r < 128) {
                hole_clean = false;
            }
        }
    }
    CHECK(hole_clean);
}

// Regression: the monochrome stroke-band path used to release the coverage
// field before analyze_stroke_band() read it, indexing coverage.value[0..w*h)
// on an emptied vector (out-of-bounds read). Tracing a constant-width band with
// preserve_strokes must complete and emit a usable document.
TEST_CASE("Monochrome preserve_strokes traces a constant-width band safely") {
    constexpr std::uint32_t W = 120;
    constexpr std::uint32_t H = 120;
    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    // A diagonal band of constant width (~7 px): the centreline path.
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const double d = std::abs((static_cast<double>(x) - static_cast<double>(y)) /
                                      std::sqrt(2.0));
            if (d < 3.5) {
                img.set_pixel(x, y, Color{20, 20, 20, 255});
            }
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Sketch);
    opts.mode = TraceMode::Monochrome;
    opts.preserve_strokes = true;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());
    CHECK(traced->document.object_count() >= 1);

    // The result must still render and roughly cover the band.
    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());
    const auto quality = evaluate_quality(img, *ren_res);
    CHECK(quality.dimensions_match);
    CHECK(quality.iou > 0.3);
}

// Ground truth for the marching-squares saddle resolution (case 5/10): a clean
// diagonal boundary is nothing but saddle cells along its whole length. The
// traced fill must neither leak across the diagonal nor eat into it — the
// current resolution keeps the segment orientation convention ("filled region
// stays on a consistent side"), which the hole/ring tests also depend on.
//
// The triangle is inset so the image corners stay white: a subject that touches
// the corners makes estimate_background() pick the dark fill as the background
// and inverts the foreground mask (a corner-touching diagonal measures IoU~0.5
// purely as that artifact, not as a tracing error).
TEST_CASE("Clean diagonal boundary traces without saddle leakage") {
    constexpr std::uint32_t W = 96;
    constexpr std::uint32_t H = 96;
    auto img_res = ImageBuffer::create(W, H, Color::white());
    REQUIRE(img_res.has_value());
    ImageBuffer& img = *img_res;
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const bool inset = x >= 16 && y >= 16 && x <= 80 && y <= 80;
            if (static_cast<int>(x) + static_cast<int>(y) < 96 && inset) {
                img.set_pixel(x, y, Color{20, 20, 20, 255});
            }
        }
    }

    TraceOptions opts = TraceOptions::from_preset(TracePreset::Logo);
    opts.mode = TraceMode::Monochrome;
    opts.auto_colors = false;
    const auto traced = trace_image(img, opts);
    REQUIRE(traced.has_value());

    auto ren_res = ichnos::render::render_document(traced->document, 0, 0, Color::white());
    REQUIRE(ren_res.has_value());
    const auto quality = evaluate_quality(img, *ren_res);
    CHECK(quality.dimensions_match);
    // The diagonal hypotenuse is nothing but saddle cells; a leaking or
    // inverted resolution drops the IoU far below this (measured ~0.97).
    CHECK(quality.iou >= 0.90);

    // No dark pixels may appear well past the diagonal (leak check), away from
    // the inset boundary so contour interpolation at the edge is not flagged.
    bool leaked = false;
    for (std::uint32_t y = 20; y + 4 < 76; ++y) {
        for (std::uint32_t x = 20; x + 4 < 76; ++x) {
            const int d = static_cast<int>(x) + static_cast<int>(y) - 96;
            if (d > 4) {
                const auto px = ren_res->pixel(x, y);
                if (px.r < 128) {
                    leaked = true;
                }
            }
        }
    }
    CHECK(!leaked);
}

// Regression: each thin line is walked exactly once by the centerline tracer
// (visited edges are tracked in a set; an edge must never be re-emitted).
TEST_CASE("Centerline extraction walks every thin line once") {
    constexpr std::uint32_t w = 32;
    constexpr std::uint32_t h = 16;
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(w) * h, 0);
    for (const std::uint32_t y : {2U, 4U, 8U, 12U}) {
        for (std::uint32_t x = 2; x < w - 2; ++x) {
            mask[static_cast<std::size_t>(y) * w + x] = 1;
        }
    }
    auto res = ichnos::trace::detail::extract_centerlines(mask, w, h, nullptr);
    REQUIRE(res.has_value());
    CHECK(res->size() == 4U);
    std::size_t points = 0;
    for (const auto& line : *res) {
        CHECK(!line.closed);
        CHECK(line.points.size() == w - 4U);  // every pixel, once, in order
        points += line.points.size();
    }
    CHECK(points == 4U * (w - 4U));
}
