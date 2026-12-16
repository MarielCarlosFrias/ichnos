#include "ichnos/geom/geom.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace ichnos::geom {

namespace {

using Vec2 = core::Point;

[[nodiscard]] Vec2 operator+(Vec2 a, Vec2 b) noexcept {
    return {a.x + b.x, a.y + b.y};
}

[[nodiscard]] Vec2 operator-(Vec2 a, Vec2 b) noexcept {
    return {a.x - b.x, a.y - b.y};
}

[[nodiscard]] Vec2 operator*(Vec2 a, double s) noexcept {
    return {a.x * s, a.y * s};
}

[[nodiscard]] double dot(Vec2 a, Vec2 b) noexcept {
    return a.x * b.x + a.y * b.y;
}

[[nodiscard]] Vec2 normalize(Vec2 v) noexcept {
    const double len = std::sqrt(dot(v, v));
    if (len < 1e-12) {
        return {0.0, 0.0};
    }
    return {v.x / len, v.y / len};
}

[[nodiscard]] Vec2 eval_cubic(const std::array<Vec2, 4>& bez, double t) noexcept {
    const double u = 1.0 - t;
    const double u2 = u * u;
    const double t2 = t * t;
    return bez[0] * (u2 * u) + bez[1] * (3.0 * u2 * t) + bez[2] * (3.0 * u * t2) +
           bez[3] * (t2 * t);
}

[[nodiscard]] Vec2 eval_cubic_d1(const std::array<Vec2, 4>& bez, double t) noexcept {
    const double u = 1.0 - t;
    return (bez[1] - bez[0]) * (3.0 * u * u) + (bez[2] - bez[1]) * (6.0 * u * t) +
           (bez[3] - bez[2]) * (3.0 * t * t);
}

[[nodiscard]] Vec2 eval_cubic_d2(const std::array<Vec2, 4>& bez, double t) noexcept {
    const double u = 1.0 - t;
    return (bez[2] - bez[1] * 2.0 + bez[0]) * (6.0 * u) +
           (bez[3] - bez[2] * 2.0 + bez[1]) * (6.0 * t);
}

[[nodiscard]] std::vector<double> chord_length_parameterize(const std::vector<Vec2>& pts,
                                                            std::size_t first,
                                                            std::size_t last) {
    const std::size_t count = last - first + 1;
    std::vector<double> u(count, 0.0);
    for (std::size_t i = first + 1; i <= last; ++i) {
        u[i - first] = u[i - first - 1] + distance(pts[i], pts[i - 1]);
    }
    const double total = u.back();
    if (total > 1e-12) {
        for (std::size_t i = 1; i < count; ++i) {
            u[i] /= total;
        }
    }
    u.back() = 1.0;
    return u;
}

[[nodiscard]] std::array<Vec2, 4> generate_bezier(const std::vector<Vec2>& pts, std::size_t first,
                                                  std::size_t last, const std::vector<double>& u,
                                                  Vec2 t_hat1, Vec2 t_hat2,
                                                  bool force_alpha_min = false) {
    const std::size_t n = last - first + 1;
    std::vector<std::array<Vec2, 2>> a_mat(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double ui = u[i];
        const double inv = 1.0 - ui;
        a_mat[i][0] = t_hat1 * (3.0 * ui * inv * inv);
        a_mat[i][1] = t_hat2 * (3.0 * ui * ui * inv);
    }

    double c00 = 0.0;
    double c01 = 0.0;
    double c11 = 0.0;
    double x0 = 0.0;
    double x1 = 0.0;

    for (std::size_t i = 0; i < n; ++i) {
        c00 += dot(a_mat[i][0], a_mat[i][0]);
        c01 += dot(a_mat[i][0], a_mat[i][1]);
        c11 += dot(a_mat[i][1], a_mat[i][1]);

        const double ui = u[i];
        const double inv = 1.0 - ui;
        const double b0 = inv * inv * inv;
        const double b1 = 3.0 * ui * inv * inv;
        const double b2 = 3.0 * ui * ui * inv;
        const double b3 = ui * ui * ui;
        const Vec2 tmp = pts[first + i] -
                         (pts[first] * (b0 + b1) + pts[last] * (b2 + b3));
        x0 += dot(a_mat[i][0], tmp);
        x1 += dot(a_mat[i][1], tmp);
    }

    const double det_c0_c1 = c00 * c11 - c01 * c01;
    double alpha_l = 0.0;
    double alpha_r = 0.0;
    if (std::abs(det_c0_c1) > 1e-12) {
        alpha_l = (x0 * c11 - x1 * c01) / det_c0_c1;
        alpha_r = (c00 * x1 - c01 * x0) / det_c0_c1;
    }

    const double seg_len = distance(pts[first], pts[last]);
    const double eps = 1e-6 * seg_len;
    if (force_alpha_min || alpha_l < eps || alpha_r < eps) {
        const double dist = seg_len / 3.0;
        alpha_l = dist;
        alpha_r = dist;
    }

    return {pts[first], pts[first] + t_hat1 * alpha_l, pts[last] + t_hat2 * alpha_r, pts[last]};
}

[[nodiscard]] double newton_raphson_root(const std::array<Vec2, 4>& bez, Vec2 p, double u) noexcept {
    const Vec2 q = eval_cubic(bez, u);
    const Vec2 q1 = eval_cubic_d1(bez, u);
    const Vec2 q2 = eval_cubic_d2(bez, u);
    const Vec2 diff = q - p;
    const double num = dot(diff, q1);
    const double den = dot(q1, q1) + dot(diff, q2);
    if (std::abs(den) < 1e-12) {
        return u;
    }
    return std::clamp(u - num / den, 0.0, 1.0);
}

void reparameterize(const std::vector<Vec2>& pts, std::size_t first, std::size_t last,
                    std::vector<double>& u, const std::array<Vec2, 4>& bez) {
    for (std::size_t i = first; i <= last; ++i) {
        u[i - first] = newton_raphson_root(bez, pts[i], u[i - first]);
    }
}

struct MaxErrorResult {
    double max_err_sq{0.0};
    std::size_t split_point{0};
};

[[nodiscard]] double distance_point_segment(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const Vec2 ab = b - a;
    const double len_sq = dot(ab, ab);
    if (len_sq <= 1e-12) {
        return distance(p, a);
    }
    const double t = std::clamp(dot(p - a, ab) / len_sq, 0.0, 1.0);
    return distance(p, a + ab * t);
}

[[nodiscard]] MaxErrorResult compute_max_error(const std::vector<Vec2>& pts, std::size_t first,
                                               std::size_t last, const std::array<Vec2, 4>& bez,
                                               const std::vector<double>& u) noexcept {
    MaxErrorResult res;
    res.split_point = (last - first + 1) / 2 + first;
    // Sample points -> curve at their parameter.
    for (std::size_t i = first + 1; i < last; ++i) {
        const Vec2 p = eval_cubic(bez, u[i - first]);
        const double d_sq = distance_sq(p, pts[i]);
        if (d_sq >= res.max_err_sq) {
            res.max_err_sq = d_sq;
            res.split_point = i;
        }
    }
    // Curve -> input polyline. Checking only the input points against the
    // curve at their own parameters misses excursions BETWEEN samples: a
    // cubic can interpolate every input vertex and still bow far outside the
    // polyline in the gaps (observed: 3.6 px sideways bulge on a 4 px stroke
    // ring, passing the point-only check because the bulge sat between two
    // staircase vertices). Sample the cubic and measure against the actual
    // polyline segments.
    constexpr int kSamples = 32;
    for (int s = 1; s < kSamples; ++s) {
        const double t = static_cast<double>(s) / static_cast<double>(kSamples);
        const Vec2 p = eval_cubic(bez, t);
        double best_sq = std::numeric_limits<double>::infinity();
        std::size_t nearest = first + 1;
        for (std::size_t i = first + 1; i < last; ++i) {
            const double d_sq = distance_sq(p, pts[i]);
            if (d_sq < best_sq) {
                best_sq = d_sq;
                nearest = i;
            }
        }
        double seg_best = best_sq;
        for (std::size_t i = first; i < last; ++i) {
            const double d = distance_point_segment(p, pts[i], pts[i + 1]);
            seg_best = std::min(seg_best, d * d);
        }
        if (seg_best >= res.max_err_sq) {
            res.max_err_sq = seg_best;
            res.split_point = nearest;
        }
    }
    return res;
}

void fit_cubic_range(const std::vector<Vec2>& pts, std::size_t first, std::size_t last,
                     Vec2 t_hat1, Vec2 t_hat2, const BezierFitOptions& opts, int depth,
                     core::PathData& out, bool force_alpha_min = false) {
    const std::size_t n = last - first + 1;
    if (n <= 1) {
        return;
    }
    if (n == 2) {
        out.line_to(pts[last]);
        return;
    }

    // Collapse nearly-collinear chains into a clean straight LineTo instead of a wobbly cubic.
    {
        const Vec2 a = pts[first];
        const Vec2 b = pts[last];
        const Vec2 ab = b - a;
        const double len_sq = dot(ab, ab);
        double max_perp_sq = 0.0;
        for (std::size_t i = first + 1; i < last; ++i) {
            double d_sq = 0.0;
            if (len_sq <= 1e-12) {
                d_sq = distance_sq(pts[i], a);
            } else {
                const double t = std::clamp(dot(pts[i] - a, ab) / len_sq, 0.0, 1.0);
                const Vec2 proj = a + ab * t;
                d_sq = distance_sq(pts[i], proj);
            }
            max_perp_sq = std::max(max_perp_sq, d_sq);
        }
        const double line_tol = opts.max_error * 0.75;
        if (max_perp_sq <= line_tol * line_tol) {
            out.line_to(pts[last]);
            return;
        }
    }

    std::vector<double> u = chord_length_parameterize(pts, first, last);
    std::array<Vec2, 4> bez = generate_bezier(pts, first, last, u, t_hat1, t_hat2, force_alpha_min);
    MaxErrorResult err = compute_max_error(pts, first, last, bez, u);

    const double err_limit_sq = opts.max_error * opts.max_error;
    const double iter_limit_sq = err_limit_sq * 4.0;

    if (err.max_err_sq <= err_limit_sq) {
        out.cubic_to(bez[1], bez[2], bez[3]);
        return;
    }

    if (err.max_err_sq <= iter_limit_sq) {
        for (std::size_t it = 0; it < opts.max_iterations; ++it) {
            reparameterize(pts, first, last, u, bez);
            bez = generate_bezier(pts, first, last, u, t_hat1, t_hat2, force_alpha_min);
            err = compute_max_error(pts, first, last, bez, u);
            if (err.max_err_sq <= err_limit_sq) {
                out.cubic_to(bez[1], bez[2], bez[3]);
                return;
            }
        }
    }

    if (depth >= 12 || err.split_point <= first || err.split_point >= last) {
        out.cubic_to(bez[1], bez[2], bez[3]);
        return;
    }

    const Vec2 t_center = normalize(pts[err.split_point - 1] - pts[err.split_point + 1]);
    fit_cubic_range(pts, first, err.split_point, t_hat1, t_center, opts, depth + 1, out, force_alpha_min);
    fit_cubic_range(pts, err.split_point, last, t_center * -1.0, t_hat2, opts, depth + 1, out,
                    force_alpha_min);
}

[[nodiscard]] bool is_corner(Vec2 prev, Vec2 curr, Vec2 next, double cos_threshold) noexcept {
    const Vec2 d1 = normalize(curr - prev);
    const Vec2 d2 = normalize(next - curr);
    const double turn_cos = std::clamp(dot(d1, d2), -1.0, 1.0);
    return turn_cos < cos_threshold;
}

// Merges runs with < 3 points into a neighbour ONLY when the corner being
// absorbed lies within max_error of the smooth cubic fitted to the merged
// range WITHOUT that corner (leave-one-out). Measuring the corner against a
// cubic fitted WITH it is vacuous on 3-point ranges: both endpoint tangents
// derive from the corner's own segments and interpolate it trivially — that
// is exactly how fase-11 round 1 destroyed cursor_surrogate. Geometry
// decides, not vertex counts. Tries both neighbours, keeps the smaller
// deviation. Non-wrapping ranges only: for closed contours the seam rotation
// (fit_bezier) already keeps runs away from the seam, and the Task-4 guard
// covers the crossing-chord mechanism.
void merge_short_runs(const std::vector<Vec2>& pts, std::vector<std::size_t>& splits,
                      const BezierFitOptions& opts) {
    const double limit_sq = opts.max_error * opts.max_error;
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t k = 0; k + 1 < splits.size(); ++k) {
            if (splits[k + 1] - splits[k] >= 2) {
                continue;  // run has at least 3 points
            }
            double best_dev_sq = std::numeric_limits<double>::infinity();
            std::size_t best_drop = splits.size();
            const auto try_candidate = [&](std::size_t first, std::size_t last, std::size_t absorbed,
                                           std::size_t drop) {
                if (last - first < 3) {
                    return;  // leaving one out must keep >= 3 points
                }
                std::vector<Vec2> sub;
                sub.reserve(last - first);
                for (std::size_t i = first; i <= last; ++i) {
                    if (i != absorbed) {
                        sub.push_back(pts[i]);
                    }
                }
                const std::size_t m = sub.size() - 1;
                const std::vector<double> u = chord_length_parameterize(sub, 0, m);
                const Vec2 t_hat1 = normalize(sub[1] - sub[0]);
                const Vec2 t_hat2 = normalize(sub[m - 1] - sub[m]);
                const auto bez = generate_bezier(sub, 0, m, u, t_hat1, t_hat2);
                double before = 0.0;
                double total = 0.0;
                for (std::size_t i = first; i < last; ++i) {
                    const double d = distance(pts[i + 1], pts[i]);
                    total += d;
                    if (i < absorbed) {
                        before += d;
                    }
                }
                const double u_abs = total > 1e-12 ? before / total : 0.5;
                const double dev_sq = distance_sq(eval_cubic(bez, u_abs), pts[absorbed]);
                if (dev_sq < best_dev_sq) {
                    best_dev_sq = dev_sq;
                    best_drop = drop;
                }
            };
            if (k > 0) {
                // prev + short: absorbed corner is splits[k], drop that split.
                try_candidate(splits[k - 1], splits[k + 1], splits[k], k);
            }
            if (k + 2 < splits.size()) {
                // short + next: absorbed corner is splits[k+1].
                try_candidate(splits[k], splits[k + 2], splits[k + 1], k + 1);
            }
            if (best_drop != splits.size() && best_dev_sq <= limit_sq) {
                splits.erase(splits.begin() + static_cast<std::ptrdiff_t>(best_drop));
                changed = true;
                break;
            }
        }
    }
}

// Proper segment intersection: interiors only, so segments sharing an
// endpoint (adjacent path segments) never count as crossing.
[[nodiscard]] bool properly_cross(Vec2 a, Vec2 b, Vec2 c, Vec2 d) noexcept {
    const Vec2 r{b.x - a.x, b.y - a.y};
    const Vec2 s{d.x - c.x, d.y - c.y};
    const double denom = r.x * s.y - r.y * s.x;
    if (std::abs(denom) < 1e-12) {
        return false;
    }
    const Vec2 qp{c.x - a.x, c.y - a.y};
    const double t = (qp.x * s.y - qp.y * s.x) / denom;
    const double u = (qp.x * r.y - qp.y * r.x) / denom;
    constexpr double kEps = 1e-9;
    return t > kEps && t < 1.0 - kEps && u > kEps && u < 1.0 - kEps;
}

[[nodiscard]] std::vector<Vec2> sample_path(const core::PathData& path, Vec2 start) {
    std::vector<Vec2> pts;
    pts.push_back(start);
    Vec2 cur = start;
    for (const auto& seg : path.segments()) {
        if (seg.command == core::PathCommand::LineTo) {
            pts.push_back(seg.p1);
            cur = seg.p1;
        } else if (seg.command == core::PathCommand::CubicTo) {
            for (int i = 1; i <= 16; ++i) {
                const double t = static_cast<double>(i) / 16.0;
                pts.push_back(eval_cubic({cur, seg.p1, seg.p2, seg.p3}, t));
            }
            cur = seg.p3;
        }
    }
    return pts;
}

[[nodiscard]] bool polylines_cross(const std::vector<Vec2>& a, const std::vector<Vec2>& b) {
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        for (std::size_t j = 0; j + 1 < b.size(); ++j) {
            if (properly_cross(a[i], a[i + 1], b[j], b[j + 1])) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool polyline_crosses_segment(const std::vector<Vec2>& poly, Vec2 c, Vec2 d) {
    for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
        if (properly_cross(poly[i], poly[i + 1], c, d)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool polyline_self_crosses(const std::vector<Vec2>& poly) {
    for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
        for (std::size_t j = i + 2; j + 1 < poly.size(); ++j) {
            if (properly_cross(poly[i], poly[i + 1], poly[j], poly[j + 1])) {
                return true;
            }
        }
    }
    return false;
}

struct GuardHistoryEntry {
    std::vector<Vec2> poly;
    double min_x{};
    double min_y{};
    double max_x{};
    double max_y{};
};

struct RunGuardState {
    Vec2 cur{};
    std::vector<GuardHistoryEntry> history;  // every previously emitted run
    bool closed{false};
    Vec2 closing_a{};
    Vec2 closing_b{};
};

// Coverage, honestly stated: a candidate run is rejected if it crosses (a)
// itself (non-adjacent sampled sub-segments), (b) ANY previously emitted run
// (bbox-prefiltered segment intersection), or (c) the closing chord (closed
// contours). Runs are emitted in contour order, so (b) covers the seam wrap
// (last run vs first) and non-adjacent middle-run crossings alike. The
// ladder's last resort still emits the original buffer if every rung crosses.
[[nodiscard]] bool candidate_crosses(const std::vector<Vec2>& poly, const RunGuardState& st) {
    if (poly.size() < 2) {
        return false;
    }
    if (polyline_self_crosses(poly)) {
        return true;
    }
    double min_x = poly[0].x;
    double max_x = poly[0].x;
    double min_y = poly[0].y;
    double max_y = poly[0].y;
    for (const Vec2& p : poly) {
        min_x = std::min(min_x, p.x);
        max_x = std::max(max_x, p.x);
        min_y = std::min(min_y, p.y);
        max_y = std::max(max_y, p.y);
    }
    for (const auto& entry : st.history) {
        if (entry.max_x < min_x || entry.min_x > max_x || entry.max_y < min_y || entry.min_y > max_y) {
            continue;
        }
        if (polylines_cross(poly, entry.poly)) {
            return true;
        }
    }
    return st.closed && polyline_crosses_segment(poly, st.closing_a, st.closing_b);
}

void append_buffer(core::PathData& out, const core::PathData& buf, RunGuardState& st, Vec2 start) {
    const std::vector<Vec2> poly = sample_path(buf, start);
    if (poly.size() >= 2) {
        GuardHistoryEntry entry;
        entry.poly = poly;
        entry.min_x = entry.max_x = poly[0].x;
        entry.min_y = entry.max_y = poly[0].y;
        for (const Vec2& p : poly) {
            entry.min_x = std::min(entry.min_x, p.x);
            entry.max_x = std::max(entry.max_x, p.x);
            entry.min_y = std::min(entry.min_y, p.y);
            entry.max_y = std::max(entry.max_y, p.y);
        }
        st.history.push_back(std::move(entry));
        st.cur = poly.back();
    }
    for (const auto& seg : buf.segments()) {
        out.add_segment(seg);
    }
}

// Fits one run into a buffer and appends it only if it passes the crossing
// checks above — the fase-10 hole mechanism (cubic crossing the closing
// chord) plus its neighbours. Fallback ladder: alpha-min refit, then split
// at the run midpoint and emit each half through this same guarded path
// (depth-capped), then (last resort) the original buffer. Early-exits on
// the first crossing found.
void emit_run_guarded(const std::vector<Vec2>& pts, std::size_t first, std::size_t last, Vec2 t_hat1,
                      Vec2 t_hat2, const BezierFitOptions& opts, RunGuardState& st,
                      core::PathData& out, int depth = 0) {
    core::PathData buf;
    fit_cubic_range(pts, first, last, t_hat1, t_hat2, opts, 0, buf);
    if (!candidate_crosses(sample_path(buf, st.cur), st)) {
        append_buffer(out, buf, st, st.cur);
        return;
    }
    core::PathData buf2;
    fit_cubic_range(pts, first, last, t_hat1, t_hat2, opts, 0, buf2, true);
    if (!candidate_crosses(sample_path(buf2, st.cur), st)) {
        append_buffer(out, buf2, st, st.cur);
        return;
    }
    if (depth < 4 && last - first >= 4) {
        const std::size_t mid = (first + last) / 2;
        const Vec2 t_mid = normalize(pts[mid - 1] - pts[mid + 1]);  // backward, like every end-tangent
        emit_run_guarded(pts, first, mid, t_hat1, t_mid, opts, st, out, depth + 1);
        emit_run_guarded(pts, mid, last, t_mid * -1.0, t_hat2, opts, st, out, depth + 1);
        return;
    }
    append_buffer(out, buf, st, st.cur);
}

}  // namespace

core::Expected<core::PathData> fit_bezier(const std::vector<core::Point>& points, bool closed,
                                          const BezierFitOptions& options) {
    if (points.empty()) {
        return core::PathData{};
    }
    if (points.size() == 1) {
        core::PathData p;
        p.move_to(points[0]);
        return p;
    }

    std::vector<core::Point> pts = points;
    if (closed && distance_sq(pts.front(), pts.back()) > 1e-9) {
        pts.push_back(pts.front());
    }

    // Turning angle threshold: if corner_angle_deg = 55, turns sharper than 55 deg split the curve.
    const double cos_thresh =
        std::cos(std::clamp(options.corner_angle_deg, 1.0, 179.0) * std::numbers::pi / 180.0);

    // Closed contours: detect corners cyclically (index 0 included) so a
    // genuine corner at the seam is a run boundary like any other, instead
    // of being smoothed over (fase-10/11). Seam ROTATION was tried and
    // reverted: it improved cursor_ai slightly but broke cursor_surrogate
    // (IoU 0.62 at Task 2, 0.9847 even after the merge fix vs 0.9886
    // baseline) — shapes with a real corner near the seam fit worse when
    // the seam is moved into their longest run. Cyclic detection + the
    // measured merge + the crossing guard carry the fix without it.
    if (closed && pts.size() >= 4) {
        const std::size_t n = pts.size() - 1;  // last point duplicates the first
        std::vector<bool> corner(n, false);
        for (std::size_t i = 0; i < n; ++i) {
            corner[i] = is_corner(pts[(i + n - 1) % n], pts[i], pts[(i + 1) % n], cos_thresh);
        }

        core::PathData out;
        out.move_to(pts.front());
        std::vector<std::size_t> splits;
        splits.push_back(0);
        for (std::size_t i = 1; i < n; ++i) {
            if (corner[i]) {
                splits.push_back(i);
            }
        }
        splits.push_back(n);
        merge_short_runs(pts, splits, options);
        RunGuardState guard;
        guard.cur = pts.front();
        guard.closed = true;
        guard.closing_a = pts[pts.size() - 2];
        guard.closing_b = pts.front();
        for (std::size_t s = 0; s + 1 < splits.size(); ++s) {
            const std::size_t first = splits[s];
            const std::size_t last = splits[s + 1];
            if (last <= first) {
                continue;
            }
            const Vec2 t_hat1 = normalize(pts[first + 1] - pts[first]);
            const Vec2 t_hat2 = normalize(pts[last - 1] - pts[last]);
            emit_run_guarded(pts, first, last, t_hat1, t_hat2, options, guard, out);
        }
        out.close();
        return out;
    }

    core::PathData out;
    out.move_to(pts.front());

    std::vector<std::size_t> splits;
    splits.push_back(0);
    for (std::size_t i = 1; i + 1 < pts.size(); ++i) {
        if (is_corner(pts[i - 1], pts[i], pts[i + 1], cos_thresh)) {
            splits.push_back(i);
        }
    }
    splits.push_back(pts.size() - 1);
    merge_short_runs(pts, splits, options);

    RunGuardState guard;
    guard.cur = pts.front();
    guard.closed = closed;
    if (closed && pts.size() >= 2) {
        guard.closing_a = pts[pts.size() - 2];
        guard.closing_b = pts.front();
    }
    for (std::size_t s = 0; s + 1 < splits.size(); ++s) {
        const std::size_t first = splits[s];
        const std::size_t last = splits[s + 1];
        if (last <= first) {
            continue;
        }
        const Vec2 t_hat1 = normalize(pts[first + 1] - pts[first]);
        const Vec2 t_hat2 = normalize(pts[last - 1] - pts[last]);
        emit_run_guarded(pts, first, last, t_hat1, t_hat2, options, guard, out);
    }

    if (closed) {
        out.close();
    }
    return out;
}

}  // namespace ichnos::geom
