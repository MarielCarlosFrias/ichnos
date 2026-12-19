#include "centerline.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <unordered_set>

namespace ichnos::trace::detail {

namespace {

[[nodiscard]] std::size_t idx_of(std::uint32_t x, std::uint32_t y, std::uint32_t w) noexcept {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
}

// 8-neighbors clockwise starting from North: P2, P3, P4, P5, P6, P7, P8, P9
constexpr std::array<int, 8> kDx{{0, 1, 1, 1, 0, -1, -1, -1}};
constexpr std::array<int, 8> kDy{{-1, -1, 0, 1, 1, 1, 0, -1}};

void zhang_suen_thin(std::vector<std::uint8_t>& img, std::uint32_t w, std::uint32_t h,
                     const std::atomic<bool>* cancel_flag) {
    if (w < 3 || h < 3) {
        return;
    }
    std::vector<std::size_t> to_remove;
    bool changed = true;
    int iter = 0;
    constexpr int kMaxIters = 1024;

    while (changed && iter < kMaxIters) {
        changed = false;
        ++iter;

        for (int pass = 0; pass < 2; ++pass) {
            if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
                return;
            }
            to_remove.clear();
            for (std::uint32_t y = 1; y + 1 < h; ++y) {
                for (std::uint32_t x = 1; x + 1 < w; ++x) {
                    const std::size_t c = idx_of(x, y, w);
                    if (img[c] == 0) {
                        continue;
                    }
                    std::array<std::uint8_t, 8> p{};
                    int b = 0;
                    for (std::size_t k = 0; k < 8; ++k) {
                        const auto nx = static_cast<std::uint32_t>(static_cast<int>(x) + kDx[k]);
                        const auto ny = static_cast<std::uint32_t>(static_cast<int>(y) + kDy[k]);
                        p[k] = img[idx_of(nx, ny, w)] != 0 ? 1U : 0U;
                        b += p[k];
                    }
                    if (b < 2 || b > 6) {
                        continue;
                    }
                    int a = 0;
                    for (std::size_t k = 0; k < 8; ++k) {
                        if (p[k] == 0 && p[(k + 1U) & 7U] == 1) {
                            ++a;
                        }
                    }
                    if (a != 1) {
                        continue;
                    }
                    // p[0]=P2, p[2]=P4, p[4]=P6, p[6]=P8
                    if (pass == 0) {
                        if ((p[0] * p[2] * p[4] == 0) && (p[2] * p[4] * p[6] == 0)) {
                            to_remove.push_back(c);
                        }
                    } else {
                        if ((p[0] * p[2] * p[6] == 0) && (p[0] * p[4] * p[6] == 0)) {
                            to_remove.push_back(c);
                        }
                    }
                }
            }
            if (!to_remove.empty()) {
                changed = true;
                for (const std::size_t r : to_remove) {
                    img[r] = 0;
                }
            }
        }
    }
}

[[nodiscard]] std::uint64_t edge_key(std::size_t a, std::size_t b) noexcept {
    const std::size_t lo = std::min(a, b);
    const std::size_t hi = std::max(a, b);
    return (static_cast<std::uint64_t>(lo) << 32U) | static_cast<std::uint64_t>(hi);
}

}  // namespace

core::Expected<std::vector<SkeletonPolyline>> extract_centerlines(
    std::vector<std::uint8_t> mask, std::uint32_t width, std::uint32_t height,
    const std::atomic<bool>* cancel_flag) {
    zhang_suen_thin(mask, width, height, cancel_flag);
    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    const std::size_t total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<std::vector<std::size_t>> adj(total);

    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t u = idx_of(x, y, width);
            if (mask[u] == 0) {
                continue;
            }
            for (std::size_t k = 0; k < 8; ++k) {
                const int nx = static_cast<int>(x) + kDx[k];
                const int ny = static_cast<int>(y) + kDy[k];
                if (nx < 0 || ny < 0 || nx >= static_cast<int>(width) ||
                    ny >= static_cast<int>(height)) {
                    continue;
                }
                const std::size_t v =
                    idx_of(static_cast<std::uint32_t>(nx), static_cast<std::uint32_t>(ny), width);
                if (mask[v] != 0) {
                    adj[u].push_back(v);
                }
            }
        }
    }

    std::vector<std::uint8_t> visited_vertex(total, 0);
    // Hash set: every walk step probes each candidate edge, so a linear scan
    // over a growing vector made extraction quadratic in the edge count.
    std::unordered_set<std::uint64_t> visited_edges;

    auto is_edge_visited = [&](std::size_t a, std::size_t b) -> bool {
        return visited_edges.contains(edge_key(a, b));
    };
    auto mark_edge = [&](std::size_t a, std::size_t b) {
        visited_edges.insert(edge_key(a, b));
    };

    std::vector<SkeletonPolyline> polylines;

    auto walk_from = [&](std::size_t start, std::size_t first_next, bool is_loop_pass) {
        SkeletonPolyline poly;
        poly.points.push_back({static_cast<double>(start % width) + 0.5,
                               static_cast<double>(start / width) + 0.5});
        visited_vertex[start] = 1;
        mark_edge(start, first_next);

        std::size_t prev = start;
        std::size_t curr = first_next;
        while (true) {
            poly.points.push_back({static_cast<double>(curr % width) + 0.5,
                                   static_cast<double>(curr / width) + 0.5});
            visited_vertex[curr] = 1;
            if (curr == start) {
                poly.closed = true;
                break;
            }
            if (adj[curr].size() != 2 && !is_loop_pass) {
                break;
            }
            std::size_t next = curr;
            for (const std::size_t cand : adj[curr]) {
                if (cand != prev && !is_edge_visited(curr, cand)) {
                    next = cand;
                    break;
                }
            }
            if (next == curr) {
                break;
            }
            mark_edge(curr, next);
            prev = curr;
            curr = next;
        }
        if (poly.points.size() >= 2) {
            polylines.push_back(std::move(poly));
        }
    };

    // Pass 1: start from endpoints (deg == 1) and junctions (deg >= 3)
    for (std::size_t u = 0; u < total; ++u) {
        if (mask[u] == 0 || adj[u].size() == 2) {
            continue;
        }
        for (const std::size_t v : adj[u]) {
            if (!is_edge_visited(u, v)) {
                walk_from(u, v, false);
            }
        }
    }

    // Pass 2: remaining isolated closed loops (all deg == 2)
    for (std::size_t u = 0; u < total; ++u) {
        if (mask[u] == 0 || visited_vertex[u] != 0 || adj[u].empty()) {
            continue;
        }
        for (const std::size_t v : adj[u]) {
            if (!is_edge_visited(u, v)) {
                walk_from(u, v, true);
                break;
            }
        }
    }

    return polylines;
}

}  // namespace ichnos::trace::detail
