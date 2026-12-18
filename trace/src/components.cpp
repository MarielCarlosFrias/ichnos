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
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    const std::size_t n = loops.size();

    // Areas and a cheap strict ordering. Containment must be strict: a loop
    // never contains a loop of equal/greater area (touching or duplicate rings
    // would otherwise form cycles).
    std::vector<double> area(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        if (loops[i].size() >= 3) {
            area[i] = std::abs(geom::signed_polygon_area(loops[i]));
        }
    }

    // Innermost strictly larger container per loop (parent). The probe is a
    // vertex of the loop, which is on its own boundary but strictly inside any
    // enclosing ring; strict area ordering makes the parent chain acyclic.
    std::vector<std::size_t> parent(n, kNone);
    std::vector<double> parent_area(n, std::numeric_limits<double>::max());
    for (std::size_t i = 0; i < n; ++i) {
        if (loops[i].size() < 3) {
            continue;
        }
        const core::Point probe = loops[i].front();
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i || loops[j].size() < 3) {
                continue;
            }
            if (area[j] <= area[i] + 1e-9) {
                continue;  // not a strict container
            }
            if (!point_in_loop(probe, loops[j])) {
                continue;
            }
            if (area[j] < parent_area[i]) {
                parent[i] = j;
                parent_area[i] = area[j];
            }
        }
    }

    // Depth parity alternates along the containment chain: even depth = filled
    // outer ring, odd depth = hole. Nested rings (an O inside an O) therefore
    // start a new component at depth 2 instead of becoming a hole of the
    // outermost ring. The hop guard keeps a malformed chain from looping.
    std::vector<std::size_t> depth(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t cur = i;
        std::size_t hops = 0;
        while (parent[cur] != kNone) {
            if (++hops > n) {
                parent[cur] = kNone;  // defensive: break a malformed cycle
                break;
            }
            cur = parent[cur];
        }
        depth[i] = hops;
    }

    std::vector<LoopComponent> comps;
    std::vector<std::size_t> comp_of_outer(n, kNone);
    // First pass: every even-depth loop is the outer ring of its own component.
    // Input order is preserved for roots.
    for (std::size_t i = 0; i < n; ++i) {
        if (depth[i] % 2U == 0U) {
            comp_of_outer[i] = comps.size();
            comps.push_back(LoopComponent{});
            comps.back().loops.push_back(loops[i]);
        }
    }
    // Second pass: odd-depth loops are holes of their immediate (even) parent.
    for (std::size_t i = 0; i < n; ++i) {
        if (depth[i] % 2U == 0U) {
            continue;
        }
        const std::size_t p = parent[i];
        if (p == kNone || comp_of_outer[p] == kNone) {
            continue;  // defensive: broken containment chain
        }
        comps[comp_of_outer[p]].loops.push_back(loops[i]);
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