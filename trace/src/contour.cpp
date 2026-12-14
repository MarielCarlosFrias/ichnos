#include "contour.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>

namespace ichnos::trace::detail {

namespace {

enum class Dir : std::uint8_t { Right = 0, Down = 1, Left = 2, Up = 3 };

[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> step_vertex(std::uint32_t x, std::uint32_t y,
                                                                  Dir d) noexcept {
    switch (d) {
        case Dir::Right:
            return {x + 1U, y};
        case Dir::Down:
            return {x, y + 1U};
        case Dir::Left:
            return {x - 1U, y};
        case Dir::Up:
            return {x, y - 1U};
    }
    return {x, y};
}

}  // namespace

std::size_t remove_small_speckles(std::vector<std::uint8_t>& mask, std::uint32_t width,
                                  std::uint32_t height, std::size_t min_area) {
    if (min_area <= 1 || width == 0 || height == 0) {
        return 0;
    }

    const std::size_t total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<std::uint8_t> visited(total, 0);
    std::vector<std::size_t> component;
    std::queue<std::size_t> q;
    std::size_t removed = 0;

    for (std::size_t idx = 0; idx < total; ++idx) {
        if (mask[idx] == 0 || visited[idx] != 0) {
            continue;
        }
        component.clear();
        visited[idx] = 1;
        q.push(idx);

        while (!q.empty()) {
            const std::size_t cur = q.front();
            q.pop();
            component.push_back(cur);

            const std::uint32_t x = static_cast<std::uint32_t>(cur % width);
            const std::uint32_t y = static_cast<std::uint32_t>(cur / width);

            auto try_push = [&](std::uint32_t nx, std::uint32_t ny) {
                const std::size_t nidx =
                    static_cast<std::size_t>(ny) * static_cast<std::size_t>(width) + nx;
                if (mask[nidx] != 0 && visited[nidx] == 0) {
                    visited[nidx] = 1;
                    q.push(nidx);
                }
            };

            if (x > 0) {
                try_push(x - 1U, y);
            }
            if (x + 1U < width) {
                try_push(x + 1U, y);
            }
            if (y > 0) {
                try_push(x, y - 1U);
            }
            if (y + 1U < height) {
                try_push(x, y + 1U);
            }
        }

        if (component.size() < min_area) {
            for (const std::size_t cidx : component) {
                mask[cidx] = 0;
            }
            ++removed;
        }
    }

    return removed;
}

core::Expected<std::vector<std::vector<core::Point>>> extract_contours(
    const std::vector<std::uint8_t>& mask, std::uint32_t width, std::uint32_t height,
    const std::atomic<bool>* cancel_flag) {
    auto is_fg = [&](std::int64_t x, std::int64_t y) noexcept -> bool {
        if (x < 0 || y < 0 || x >= static_cast<std::int64_t>(width) ||
            y >= static_cast<std::int64_t>(height)) {
            return false;
        }
        return mask[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)] != 0;
    };

    // Bitmask of outgoing directed edges per grid vertex (0..W, 0..H).
    const std::size_t gw = static_cast<std::size_t>(width) + 1U;
    const std::size_t gh = static_cast<std::size_t>(height) + 1U;
    std::vector<std::uint8_t> out_edges(gw * gh, 0);

    auto add_edge = [&](std::uint32_t vx, std::uint32_t vy, Dir d) noexcept {
        out_edges[static_cast<std::size_t>(vy) * gw + vx] |=
            static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(d));
    };

    for (std::uint32_t y = 0; y < height; ++y) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            return core::Unexpected(
                core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        for (std::uint32_t x = 0; x < width; ++x) {
            if (!is_fg(x, y)) {
                continue;
            }
            const auto ix = static_cast<std::int64_t>(x);
            const auto iy = static_cast<std::int64_t>(y);
            if (!is_fg(ix, iy - 1)) {
                add_edge(x, y, Dir::Right);
            }
            if (!is_fg(ix + 1, iy)) {
                add_edge(x + 1U, y, Dir::Down);
            }
            if (!is_fg(ix, iy + 1)) {
                add_edge(x + 1U, y + 1U, Dir::Left);
            }
            if (!is_fg(ix - 1, iy)) {
                add_edge(x, y + 1U, Dir::Up);
            }
        }
    }

    std::vector<std::vector<core::Point>> contours;

    for (std::uint32_t sy = 0; sy < gh; ++sy) {
        for (std::uint32_t sx = 0; sx < gw; ++sx) {
            while (out_edges[static_cast<std::size_t>(sy) * gw + sx] != 0) {
                if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
                }
                const std::uint8_t start_mask = out_edges[static_cast<std::size_t>(sy) * gw + sx];
                Dir cur_dir = Dir::Right;
                for (std::uint8_t d = 0; d < 4; ++d) {
                    if ((start_mask & (1U << d)) != 0) {
                        cur_dir = static_cast<Dir>(d);
                        break;
                    }
                }

                std::vector<core::Point> loop;
                std::uint32_t vx = sx;
                std::uint32_t vy = sy;
                Dir prev_dir = cur_dir;
                bool first_step = true;

                while (true) {
                    const std::size_t v_idx = static_cast<std::size_t>(vy) * gw + vx;
                    std::uint8_t& mask_ref = out_edges[v_idx];

                    Dir next_dir = cur_dir;
                    if (first_step) {
                        next_dir = cur_dir;
                        first_step = false;
                    } else {
                        // Prefer right-turn (relative to Y-down foreground on right) to keep
                        // contours non-intersecting at checkerboard corners:
                        // order: (prev + 1) % 4 (right turn), prev (straight), (prev + 3) % 4 (left).
                        const std::array<Dir, 4> order{{
                            static_cast<Dir>((static_cast<std::uint8_t>(prev_dir) + 1U) & 3U),
                            prev_dir,
                            static_cast<Dir>((static_cast<std::uint8_t>(prev_dir) + 3U) & 3U),
                            static_cast<Dir>((static_cast<std::uint8_t>(prev_dir) + 2U) & 3U),
                        }};
                        bool found = false;
                        for (const Dir cand : order) {
                            if ((mask_ref & (1U << static_cast<std::uint8_t>(cand))) != 0) {
                                next_dir = cand;
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            break;
                        }
                    }

                    mask_ref &= static_cast<std::uint8_t>(~(1U << static_cast<std::uint8_t>(next_dir)));

                    // Only emit a polygon vertex when direction changes (collinear compression!).
                    if (loop.empty() || next_dir != prev_dir) {
                        loop.push_back({static_cast<double>(vx), static_cast<double>(vy)});
                    }

                    const auto [nx, ny] = step_vertex(vx, vy, next_dir);
                    vx = nx;
                    vy = ny;
                    prev_dir = next_dir;

                    if (vx == sx && vy == sy) {
                        break;
                    }
                }

                if (loop.size() >= 3) {
                    contours.push_back(std::move(loop));
                }
            }
        }
    }

    return contours;
}

std::vector<core::Point> relax_pixel_contour(const std::vector<core::Point>& poly, int passes) {
    if (poly.size() < 4 || passes <= 0) {
        return poly;
    }
    // Resample long straight edges at ~1px intervals? No, the contour already has vertices at
    // direction changes, so short 1px staircase legs have length ~1 while long straight runs
    // have length >> 2. Only relax vertices whose adjacent edges are both short (staircase)!
    std::vector<core::Point> cur = poly;
    std::vector<core::Point> next(poly.size());
    const std::size_t n = poly.size();

    for (int pass = 0; pass < passes; ++pass) {
        for (std::size_t i = 0; i < n; ++i) {
            const core::Point& prev = cur[(i + n - 1) % n];
            const core::Point& pt = cur[i];
            const core::Point& nxt = cur[(i + 1) % n];
            const double d1 = std::hypot(pt.x - prev.x, pt.y - prev.y);
            const double d2 = std::hypot(nxt.x - pt.x, nxt.y - pt.y);
            if (std::min(d1, d2) <= 2.5 && std::max(d1, d2) <= 12.0) {
                next[i] = {0.22 * prev.x + 0.56 * pt.x + 0.22 * nxt.x,
                           0.22 * prev.y + 0.56 * pt.y + 0.22 * nxt.y};
            } else {
                next[i] = pt;
            }
        }
        cur.swap(next);
    }
    return cur;
}

}  // namespace ichnos::trace::detail
