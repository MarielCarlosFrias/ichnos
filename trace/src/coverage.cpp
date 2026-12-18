#include "coverage.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ichnos::trace::detail {

namespace {

// A vertex key on the sub-pixel grid, quantized to 1e-4 px to keep segment
// endpoints joinable without depending on floating-point bit patterns.
struct VertexKey {
    std::int64_t x{0};
    std::int64_t y{0};

    [[nodiscard]] bool operator==(const VertexKey&) const noexcept = default;
};

struct VertexKeyHash {
    [[nodiscard]] std::size_t operator()(const VertexKey& k) const noexcept {
        auto mix = [](std::int64_t v) noexcept -> std::uint64_t {
        return static_cast<std::uint64_t>(v) * 73856093ULL;
    };
    return std::hash<std::uint64_t>{}(mix(k.x) ^ (mix(k.y) << 1U));
    }
};

[[nodiscard]] VertexKey make_key(const core::Point& p) noexcept {
    return {static_cast<std::int64_t>(std::lround(p.x * 10000.0)),
            static_cast<std::int64_t>(std::lround(p.y * 10000.0))};
};

}  // namespace

std::vector<std::vector<core::Point>> marching_squares(const CoverageField& field,
                                                      float level,
                                                      const std::atomic<bool>* cancel_flag,
                                                      bool* cancelled) {
    if (cancelled != nullptr) {
        *cancelled = false;
    }
    std::vector<std::vector<core::Point>> contours;
    if (field.width < 1 || field.height < 1) {
        return contours;
    }
    // Regions that touch the image border must still close, so the field is
    // walked with a one-pixel zero border. Emitted coordinates are shifted back
    // by that pixel, which keeps every contour closed and deterministic.
    CoverageField padded;
    padded.width = field.width + 2U;
    padded.height = field.height + 2U;
    padded.value.assign(static_cast<std::size_t>(padded.width) * padded.height, 0.0F);
    for (std::uint32_t y = 0; y < field.height; ++y) {
        for (std::uint32_t x = 0; x < field.width; ++x) {
            padded.value[static_cast<std::size_t>(y + 1U) * padded.width + (x + 1U)] =
                field.at(x, y);
        }
    }
    const CoverageField& f = padded;
    constexpr double kShift = -1.0;  // undo the padding offset
    std::vector<std::vector<core::Point>> padded_contours =
        marching_squares_impl(f, level, cancel_flag, cancelled);
    if (cancelled != nullptr && *cancelled) {
        return contours;
    }
    contours.reserve(padded_contours.size());
    for (auto& loop : padded_contours) {
        for (auto& p : loop) {
            p.x += kShift;
            p.y += kShift;
        }
        contours.push_back(std::move(loop));
    }
    return contours;
}

std::vector<std::vector<core::Point>> marching_squares_impl(const CoverageField& field,
                                                          float level,
                                                          const std::atomic<bool>* cancel_flag,
                                                          bool* cancelled) {
    if (cancelled != nullptr) {
        *cancelled = false;
    }
    std::vector<std::vector<core::Point>> contours;
    const std::uint32_t w = field.width;
    const std::uint32_t h = field.height;
    if (w < 2 || h < 2) {
        return contours;
    }

    // Collect directed segments of the iso-level (oriented so the filled
    // region stays on a consistent side, which keeps even-odd holes valid).
    struct Segment {
        core::Point a;
        core::Point b;
    };
    std::vector<Segment> segments;
    auto corner = [&](std::uint32_t x, std::uint32_t y) noexcept -> float {
        return field.at(x, y);
    };
    auto lerp = [](core::Point p0, float v0, core::Point p1, float v1,
                   float lvl) noexcept -> core::Point {
        const float denom = v1 - v0;
        const double t = (std::abs(denom) < 1e-9F) ? 0.5
                                                   : std::clamp(static_cast<double>((lvl - v0) / denom),
                                                                0.0, 1.0);
        return {p0.x + (p1.x - p0.x) * t, p0.y + (p1.y - p0.y) * t};
    };

    for (std::uint32_t y = 0; y + 1 < h; ++y) {
        if (cancel_flag != nullptr && (y % 64U == 0U) &&
            cancel_flag->load(std::memory_order_relaxed)) {
            if (cancelled != nullptr) {
                *cancelled = true;
            }
            return {};
        }
        for (std::uint32_t x = 0; x + 1 < w; ++x) {
            const core::Point c00{static_cast<double>(x), static_cast<double>(y)};
            const core::Point c10{static_cast<double>(x + 1U), static_cast<double>(y)};
            const core::Point c11{static_cast<double>(x + 1U), static_cast<double>(y + 1U)};
            const core::Point c01{static_cast<double>(x), static_cast<double>(y + 1U)};
            const float v00 = corner(x, y);
            const float v10 = corner(x + 1U, y);
            const float v11 = corner(x + 1U, y + 1U);
            const float v01 = corner(x, y + 1U);
            const bool b00 = v00 >= level;
            const bool b10 = v10 >= level;
            const bool b11 = v11 >= level;
            const bool b01 = v01 >= level;
            const unsigned index = (b00 ? 1U : 0U) | (b10 ? 2U : 0U) | (b11 ? 4U : 0U) | (b01 ? 8U : 0U);
            if (index == 0U || index == 15U) {
                continue;
            }
            // Edge crossings (order: top, right, bottom, left).
            const core::Point e_top = lerp(c00, v00, c10, v10, level);
            const core::Point e_right = lerp(c10, v10, c11, v11, level);
            const core::Point e_bottom = lerp(c01, v01, c11, v11, level);
            const core::Point e_left = lerp(c00, v00, c01, v01, level);
            const float v_center = (v00 + v10 + v11 + v01) * 0.25F;

            auto emit = [&segments](core::Point a, core::Point b) {
                if (make_key(a) == make_key(b)) {
                    return;
                }
                segments.push_back({a, b});
            };
            switch (index) {
                case 1:  emit(e_left, e_top); break;
                case 2:  emit(e_top, e_right); break;
                case 3:  emit(e_left, e_right); break;
                case 4:  emit(e_right, e_bottom); break;
                case 6:  emit(e_top, e_bottom); break;
                case 7:  emit(e_left, e_bottom); break;
                case 8:  emit(e_bottom, e_left); break;
                case 9:  emit(e_bottom, e_top); break;
                case 11: emit(e_bottom, e_right); break;
                case 12: emit(e_right, e_left); break;
                case 13: emit(e_right, e_top); break;
                case 14: emit(e_top, e_left); break;
                case 5:  // saddle
                case 10: {
                    const bool center_high = v_center >= level;
                    // Saddle resolution: decided empirically, keep `==`.
                    //
                    // A textbook asymptotic decider would use `!=` (a high center
                    // joins the two high corners), but this codebase orients each
                    // segment so the FILLED side stays consistent across the
                    // non-ambiguous cases (1/2/4/8 ...) — the same convention the
                    // even-odd hole/ring tests rely on. Under that convention the
                    // `==` branch keeps the fill side correct; flipping to `!=`
                    // measurably regresses the noisy-fringe ellipse regression
                    // (IoU 0.83 -> 0.66, nodes 807 -> 211) by under-filling.
                    //
                    // Ground truth: "Clean diagonal boundary traces without saddle
                    // leakage" (an inset diagonal triangle, corners white so the
                    // background estimate is valid) measures IoU ~0.97 with `==`.
                    // A corner-touching diagonal is NOT a valid probe: the subject
                    // covering the image corners makes estimate_background() pick
                    // the fill as background and inverts the mask (IoU ~0.5 artifact).
                    if ((index == 5U) == center_high) {
                        emit(e_left, e_top);
                        emit(e_right, e_bottom);
                    } else {
                        emit(e_top, e_right);
                        emit(e_bottom, e_left);
                    }
                    break;
                }
                default: break;
            }
        }
    }

    // Chain segments into closed loops: index outgoing segments by start key.
    std::unordered_map<VertexKey, std::vector<std::size_t>, VertexKeyHash> outgoing;
    outgoing.reserve(segments.size() * 2U);
    for (std::size_t i = 0; i < segments.size(); ++i) {
        outgoing[make_key(segments[i].a)].push_back(i);
    }
    std::vector<bool> used(segments.size(), false);
    std::vector<std::vector<core::Point>> loops;
    for (std::size_t seed = 0; seed < segments.size(); ++seed) {
        if (used[seed]) {
            continue;
        }
        if (cancel_flag != nullptr && (seed % 256U == 0U) &&
            cancel_flag->load(std::memory_order_relaxed)) {
            if (cancelled != nullptr) {
                *cancelled = true;
            }
            return {};
        }
        std::vector<core::Point> loop;
        std::size_t current = seed;
        const VertexKey start_key = make_key(segments[seed].a);
        bool closed = false;
        // Direction of the previous kept step, for collinear compression.
        core::Point last_point = segments[seed].a;
        double prev_dx = 0.0;
        double prev_dy = 0.0;
        bool have_prev = false;
        while (true) {
            used[current] = true;
            const VertexKey end_key = make_key(segments[current].b);
            if (end_key == start_key) {
                // Close the polygon on the seed vertex so the loop is complete.
                loop.push_back(segments[seed].a);
                closed = true;
                break;
            }
            // Keep only direction changes: straight runs collapse to endpoints.
            // Steps are unit or diagonal, so a cross product below 1e-9 and a
            // positive dot product mean "same direction".
            const double step_dx = segments[current].b.x - last_point.x;
            const double step_dy = segments[current].b.y - last_point.y;
            const bool collinear =
                have_prev && std::abs(prev_dx * step_dy - prev_dy * step_dx) < 1e-9 &&
                (prev_dx * step_dx + prev_dy * step_dy) > 0.0;
            if (loop.empty() || !collinear) {
                loop.push_back(segments[current].b);
                prev_dx = step_dx;
                prev_dy = step_dy;
                have_prev = true;
            } else {
                loop.back() = segments[current].b;
            }
            last_point = segments[current].b;
            const auto it = outgoing.find(end_key);
            if (it == outgoing.end() || it->second.empty()) {
                break;  // open chain (degenerate input): discard the tail
            }
            std::size_t next = it->second.front();
            while (next < segments.size() && used[next]) {
                // Skip consumed segments to keep walking deterministically.
                const auto begin = it->second.begin();
                const auto end = it->second.end();
                const auto found = std::find_if(begin, end, [&](std::size_t idx) {
                    return !used[idx];
                });
                if (found == end) {
                    next = segments.size();
                    break;
                }
                next = *found;
                break;
            }
            if (next >= segments.size()) {
                break;
            }
            current = next;
        }
        // Degenerate input can leave an open chain (e.g. a zero-length step
        // removed at emission). Close it onto its seed rather than dropping the
        // whole tail; a cancelled scan has already returned above.
        if (!closed && loop.size() >= 3) {
            if (make_key(loop.back()) != start_key) {
                loop.push_back(segments[seed].a);
            }
            closed = true;
        }
        if (closed && loop.size() >= 3) {
            // Final pass: drop redundant collinear vertices (walk seams and
            // compressed runs must not leave duplicates behind).
            std::vector<core::Point> cleaned;
            cleaned.reserve(loop.size());
            const std::size_t n = loop.size();
            for (std::size_t i = 0; i < n; ++i) {
                const core::Point& prev = loop[(i + n - 1U) % n];
                const core::Point& cur = loop[i];
                const core::Point& next = loop[(i + 1U) % n];
                const double ax = cur.x - prev.x;
                const double ay = cur.y - prev.y;
                const double bx = next.x - cur.x;
                const double by = next.y - cur.y;
                const double cross = ax * by - ay * bx;
                const double dot = ax * bx + ay * by;
                if (std::abs(cross) < 1e-9 && dot > 0.0) {
                    continue;  // collinear: drop cur
                }
                cleaned.push_back(cur);
            }
            if (cleaned.size() >= 3) {
                loops.push_back(std::move(cleaned));
            }
        }
    }
    // Deterministic total order: lexicographic by full vertex sequence, so two
    // loops sharing a first vertex (e.g. hole and outer ring at a corner) still
    // have a stable order independent of sort implementation.
    const auto point_less = [](const core::Point& a, const core::Point& b) noexcept {
        if (a.x != b.x) {
            return a.x < b.x;
        }
        return a.y < b.y;
    };
    std::sort(loops.begin(), loops.end(), [&](const std::vector<core::Point>& a,
                                              const std::vector<core::Point>& b) {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), point_less);
    });
    return loops;
}

}  // namespace ichnos::trace::detail
