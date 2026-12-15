#include "ichnos/geom/primitive_fit.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "ichnos/geom/geom.hpp"

namespace ichnos::geom {

namespace {

[[nodiscard]] double point_to_segment_dist(core::Point p, core::Point a, core::Point b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len_sq = dx * dx + dy * dy;
    if (len_sq <= 1e-12) {
        return distance(p, a);
    }
    const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq, 0.0, 1.0);
    return distance(p, {a.x + t * dx, a.y + t * dy});
}

}  // namespace

std::optional<DetectedPrimitive> detect_primitive(const std::vector<core::Point>& closed_poly,
                                                  double max_error) noexcept {
    if (closed_poly.size() < 4 || max_error <= 0.0) {
        return std::nullopt;
    }

    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    for (const auto& pt : closed_poly) {
        min_x = std::min(min_x, pt.x);
        min_y = std::min(min_y, pt.y);
        max_x = std::max(max_x, pt.x);
        max_y = std::max(max_y, pt.y);
    }

    const double w = max_x - min_x;
    const double h = max_y - min_y;
    if (w < 4.0 || h < 4.0) {
        return std::nullopt;
    }

    // 1. Test axis-aligned rectangle fit
    double max_rect_err = 0.0;
    const core::Point tl{min_x, min_y};
    const core::Point tr{max_x, min_y};
    const core::Point br{max_x, max_y};
    const core::Point bl{min_x, max_y};
    for (const auto& pt : closed_poly) {
        const double d = std::min({
            point_to_segment_dist(pt, tl, tr),
            point_to_segment_dist(pt, tr, br),
            point_to_segment_dist(pt, br, bl),
            point_to_segment_dist(pt, bl, tl),
        });
        max_rect_err = std::max(max_rect_err, d);
        if (max_rect_err > max_error) {
            break;
        }
    }
    // Also verify area ratio matches a filled rectangle (~1.0)
    const double poly_area = std::abs(signed_polygon_area(closed_poly));
    const double rect_area = w * h;
    if (max_rect_err <= max_error && rect_area > 1e-6 &&
        std::abs(poly_area - rect_area) / rect_area < 0.08) {
        return core::RectGeometry{min_x, min_y, w, h, 0.0, 0.0};
    }

    // 2. Test ellipse / circle fit (requires enough samples to distinguish from rounded rect)
    if (closed_poly.size() >= 12) {
        const double cx = (min_x + max_x) * 0.5;
        const double cy = (min_y + max_y) * 0.5;
        double rx = w * 0.5;
        double ry = h * 0.5;
        if (std::abs(rx - ry) <= std::max(1.0, max_error * 0.5)) {
            const double r = (rx + ry) * 0.5;
            rx = r;
            ry = r;
        }
        // Refine radii by second moments: for points distributed around the
        // ellipse, E[(x-cx)^2] = rx^2/2. Bbox extremes overestimate radii by
        // up to ~1 px on raster contours, which pushed the emitted ellipse
        // outside the deviation budget for clean discs.
        {
            double mx2 = 0.0;
            double my2 = 0.0;
            for (const auto& pt : closed_poly) {
                mx2 += (pt.x - cx) * (pt.x - cx);
                my2 += (pt.y - cy) * (pt.y - cy);
            }
            const double n = static_cast<double>(closed_poly.size());
            const double refine_x = std::sqrt(2.0 * mx2 / n);
            const double refine_y = std::sqrt(2.0 * my2 / n);
            if (refine_x > 1e-6 && refine_y > 1e-6) {
                rx = refine_x;
                ry = refine_y;
                if (std::abs(rx - ry) <= std::max(1.0, max_error * 0.5)) {
                    const double r = (rx + ry) * 0.5;
                    rx = r;
                    ry = r;
                }
            }
        }

        double max_ell_err = 0.0;
        for (const auto& pt : closed_poly) {
            const double nx = (pt.x - cx) / rx;
            const double ny = (pt.y - cy) / ry;
            const double rad = std::hypot(nx, ny);
            // Approximate radial pixel error
            const double approx_dist = std::abs(rad - 1.0) * std::min(rx, ry);
            max_ell_err = std::max(max_ell_err, approx_dist);
            if (max_ell_err > max_error * 1.35) {
                break;
            }
        }

        const double ell_area = std::numbers::pi * rx * ry;
        if (max_ell_err <= max_error * 1.35 && ell_area > 1e-6 &&
            std::abs(poly_area - ell_area) / ell_area < 0.08) {
            return core::EllipseGeometry{cx, cy, rx, ry};
        }
    }

    return std::nullopt;
}

std::vector<core::Point> snap_near_axis_corners(const std::vector<core::Point>& points,
                                                double max_angle_deg) {
    if (points.size() < 3) {
        return points;
    }
    std::vector<core::Point> out = points;
    const double tan_thresh = std::tan(std::clamp(max_angle_deg, 0.1, 15.0) * std::numbers::pi / 180.0);

    for (std::size_t i = 0; i + 1 < out.size(); ++i) {
        const double dx = out[i + 1].x - out[i].x;
        const double dy = out[i + 1].y - out[i].y;
        const double adx = std::abs(dx);
        const double ady = std::abs(dy);
        if (adx > 4.0 && ady <= adx * tan_thresh) {
            const double avg_y = (out[i].y + out[i + 1].y) * 0.5;
            out[i].y = avg_y;
            out[i + 1].y = avg_y;
        } else if (ady > 4.0 && adx <= ady * tan_thresh) {
            const double avg_x = (out[i].x + out[i + 1].x) * 0.5;
            out[i].x = avg_x;
            out[i + 1].x = avg_x;
        }
    }
    return out;
}

}  // namespace ichnos::geom
