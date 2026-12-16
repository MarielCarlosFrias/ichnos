#include "ichnos/trace/components.hpp"

#include "ichnos/geom/geom.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>

namespace ichnos::trace {

namespace {

// Ray cast: is p inside the closed ring?
[[nodiscard]] bool point_in_loop(core::Point p, const std::vector<core::Point>& loop) {
    bool inside = false;
    for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
        const core::Point& a = loop[i];
        const core::Point& b = loop[j];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

[[nodiscard]] double loop_perimeter(const std::vector<core::Point>& loop) {
    double total = 0.0;
    for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
        const double dx = loop[i].x - loop[j].x;
        const double dy = loop[i].y - loop[j].y;
        total += std::sqrt(dx * dx + dy * dy);
    }
    return total;
}

[[nodiscard]] core::Rect loop_bounds(const std::vector<core::Point>& loop) {
    double min_x = std::numeric_limits<double>::max();
    double min_y = std::numeric_limits<double>::max();
    double max_x = std::numeric_limits<double>::lowest();
    double max_y = std::numeric_limits<double>::lowest();
    for (const auto& p : loop) {
        min_x = std::min(min_x, p.x);
        min_y = std::min(min_y, p.y);
        max_x = std::max(max_x, p.x);
        max_y = std::max(max_y, p.y);
    }
    return core::Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

}  // namespace

std::vector<LoopComponent> split_loops_into_components(
    const std::vector<std::vector<core::Point>>& loops) {
    // Innermost containing loop per loop (parent), then root per chain.
    std::vector<std::size_t> parent(loops.size(), static_cast<std::size_t>(-1));
    std::vector<double> parent_area(loops.size(), std::numeric_limits<double>::max());
    for (std::size_t i = 0; i < loops.size(); ++i) {
        if (loops[i].size() < 3) {
            continue;
        }
        const core::Point probe = loops[i].front();
        for (std::size_t j = 0; j < loops.size(); ++j) {
            if (j == i || loops[j].size() < 3) {
                continue;
            }
            if (!point_in_loop(probe, loops[j])) {
                continue;
            }
            const double area = std::abs(geom::signed_polygon_area(loops[j]));
            if (area < parent_area[i]) {
                parent[i] = j;
                parent_area[i] = area;
            }
        }
    }

    std::vector<LoopComponent> comps;
    std::vector<std::size_t> comp_of_root(loops.size(), static_cast<std::size_t>(-1));
    for (std::size_t i = 0; i < loops.size(); ++i) {
        std::size_t root = i;
        std::size_t hops = 0;
        while (parent[root] != static_cast<std::size_t>(-1) && hops++ <= loops.size()) {
            root = parent[root];
        }
        if (parent[i] == static_cast<std::size_t>(-1) && i == root) {
            comp_of_root[i] = comps.size();
            comps.push_back(LoopComponent{});
            comps.back().loops.push_back(loops[i]);
        }
    }
    // Second pass: attach contained loops to their root's component.
    for (std::size_t i = 0; i < loops.size(); ++i) {
        std::size_t root = i;
        std::size_t hops = 0;
        while (parent[root] != static_cast<std::size_t>(-1) && hops++ <= loops.size()) {
            root = parent[root];
        }
        if (root == i) {
            continue;
        }
        const std::size_t ci = comp_of_root[root];
        if (ci == static_cast<std::size_t>(-1)) {
            continue;  // defensive: broken containment chain
        }
        comps[ci].loops.push_back(loops[i]);
    }
    for (auto& comp : comps) {
        core::Rect union_bounds{};
        bool first = true;
        for (const auto& loop : comp.loops) {
            const core::Rect b = loop_bounds(loop);
            if (first) {
                union_bounds = b;
                first = false;
            } else {
                const double right = std::max(union_bounds.right(), b.right());
                const double bottom = std::max(union_bounds.bottom(), b.bottom());
                union_bounds = core::Rect{std::min(union_bounds.x, b.x),
                                          std::min(union_bounds.y, b.y),
                                          right - std::min(union_bounds.x, b.x),
                                          bottom - std::min(union_bounds.y, b.y)};
            }
        }
        comp.bounds = union_bounds;
    }
    return comps;
}

double estimated_stroke_thickness(const LoopComponent& comp) {
    if (comp.loops.size() < 2 || comp.loops[0].size() < 3) {
        return std::numeric_limits<double>::infinity();
    }
    const double outer_area = std::abs(geom::signed_polygon_area(comp.loops[0]));
    double hole_area = 0.0;
    for (std::size_t i = 1; i < comp.loops.size(); ++i) {
        hole_area += std::abs(geom::signed_polygon_area(comp.loops[i]));
    }
    const double perimeter = loop_perimeter(comp.loops[0]);
    if (perimeter <= 1e-9) {
        return std::numeric_limits<double>::infinity();
    }
    return (outer_area - hole_area) / perimeter;
}

std::vector<LoopComponent> sort_reading_order(std::vector<LoopComponent> comps) {
    if (comps.size() < 2) {
        return comps;
    }
    std::vector<double> heights;
    heights.reserve(comps.size());
    for (const auto& comp : comps) {
        heights.push_back(comp.bounds.height);
    }
    std::sort(heights.begin(), heights.end());
    const double median = heights[heights.size() / 2];
    const double band = median > 1e-9 ? median * 0.6 : 1.0;
    std::stable_sort(comps.begin(), comps.end(), [band](const LoopComponent& a,
                                                        const LoopComponent& b) {
        const double row_a = std::floor((a.bounds.y + a.bounds.height * 0.5) / band);
        const double row_b = std::floor((b.bounds.y + b.bounds.height * 0.5) / band);
        if (row_a != row_b) {
            return row_a < row_b;
        }
        return a.bounds.x < b.bounds.x;
    });
    return comps;
}

}  // namespace ichnos::trace