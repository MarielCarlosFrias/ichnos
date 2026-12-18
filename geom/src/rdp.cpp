#include "ichnos/geom/geom.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ichnos::geom {

namespace {

[[nodiscard]] double perpendicular_distance_sq(core::Point p, core::Point a,
                                               core::Point b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len_sq = dx * dx + dy * dy;
    if (len_sq <= 1e-12) {
        return distance_sq(p, a);
    }
    const double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq;
    const double proj_x = a.x + t * dx;
    const double proj_y = a.y + t * dy;
    return (p.x - proj_x) * (p.x - proj_x) + (p.y - proj_y) * (p.y - proj_y);
}

// Iterative Ramer-Douglas-Peucker over an explicit stack. The recursive form
// recursed O(n) deep in the worst case (the farthest point repeatedly landing
// on a range endpoint), which overflows the call stack on the long paths the
// parser accepts (up to max_path_segments points). Same result, bounded memory.
void rdp_iterative(const std::vector<core::Point>& pts, std::size_t first, std::size_t last,
                   double eps_sq, std::vector<bool>& keep) {
    if (last <= first + 1) {
        return;
    }
    std::vector<std::pair<std::size_t, std::size_t>> stack;
    stack.push_back({first, last});
    while (!stack.empty()) {
        const auto [lo, hi] = stack.back();
        stack.pop_back();
        if (hi <= lo + 1) {
            continue;
        }
        double max_dist_sq = -1.0;
        std::size_t max_idx = lo;
        for (std::size_t i = lo + 1; i < hi; ++i) {
            const double d_sq = perpendicular_distance_sq(pts[i], pts[lo], pts[hi]);
            if (d_sq > max_dist_sq) {
                max_dist_sq = d_sq;
                max_idx = i;
            }
        }
        if (max_dist_sq > eps_sq) {
            keep[max_idx] = true;
            stack.push_back({max_idx, hi});
            stack.push_back({lo, max_idx});
        }
    }
}

}  // namespace

double distance_sq(core::Point a, core::Point b) noexcept {
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

double distance(core::Point a, core::Point b) noexcept {
    return std::sqrt(distance_sq(a, b));
}

double signed_polygon_area(const std::vector<core::Point>& pts) noexcept {
    if (pts.size() < 3) {
        return 0.0;
    }
    double area = 0.0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        const core::Point& p0 = pts[i];
        const core::Point& p1 = pts[(i + 1) % pts.size()];
        area += (p0.x * p1.y - p1.x * p0.y);
    }
    return 0.5 * area;
}

std::vector<core::Point> simplify_rdp(const std::vector<core::Point>& points, double epsilon,
                                      bool closed) {
    if (points.size() <= 2 || epsilon <= 0.0) {
        return points;
    }

    const double eps_sq = epsilon * epsilon;

    if (!closed) {
        std::vector<bool> keep(points.size(), false);
        keep.front() = true;
        keep.back() = true;
        rdp_iterative(points, 0, points.size() - 1, eps_sq, keep);
        std::vector<core::Point> result;
        result.reserve(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (keep[i]) {
                result.push_back(points[i]);
            }
        }
        return result;
    }

    if (points.size() <= 3) {
        return points;
    }

    // For a closed polygon, find the vertex farthest from points[0] to split into two open chains.
    std::size_t split_idx = 0;
    double best_d_sq = -1.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const double d_sq = distance_sq(points[0], points[i]);
        if (d_sq > best_d_sq) {
            best_d_sq = d_sq;
            split_idx = i;
        }
    }

    std::vector<core::Point> chain1(points.begin(),
                                    points.begin() + static_cast<std::ptrdiff_t>(split_idx + 1));
    std::vector<core::Point> chain2(points.begin() + static_cast<std::ptrdiff_t>(split_idx),
                                    points.end());
    chain2.push_back(points.front());

    auto simp1 = simplify_rdp(chain1, epsilon, false);
    auto simp2 = simplify_rdp(chain2, epsilon, false);

    std::vector<core::Point> merged;
    merged.reserve(simp1.size() + simp2.size());
    for (std::size_t i = 0; i + 1 < simp1.size(); ++i) {
        merged.push_back(simp1[i]);
    }
    for (std::size_t i = 0; i + 1 < simp2.size(); ++i) {
        merged.push_back(simp2[i]);
    }
    return merged;
}

}  // namespace ichnos::geom
