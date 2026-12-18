#include "ichnos/trace/trace.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "centerline.hpp"
#include "contour.hpp"
#include "coverage.hpp"
#include "ichnos/trace/components.hpp"
#include "lab.hpp"
#include "ichnos/geom/geom.hpp"
#include "ichnos/geom/primitive_fit.hpp"
#include "pixel_art.hpp"
#include "quantize.hpp"

namespace ichnos::trace {

namespace {

[[nodiscard]] std::uint8_t compute_otsu_threshold(const std::vector<std::uint8_t>& lum) noexcept {
    if (lum.empty()) {
        return 128U;
    }
    std::array<std::uint64_t, 256> hist{};
    for (const std::uint8_t v : lum) {
        ++hist[v];
    }
    const double total = static_cast<double>(lum.size());
    double sum_all = 0.0;
    for (std::size_t t = 0; t < 256; ++t) {
        sum_all += static_cast<double>(t) * static_cast<double>(hist[t]);
    }

    double sum_bg = 0.0;
    double weight_bg = 0.0;
    double max_var = -1.0;
    std::uint8_t best_thresh = 128U;

    for (std::size_t t = 0; t < 256; ++t) {
        weight_bg += static_cast<double>(hist[t]);
        if (weight_bg <= 0.0) {
            continue;
        }
        const double weight_fg = total - weight_bg;
        if (weight_fg <= 0.0) {
            break;
        }
        sum_bg += static_cast<double>(t) * static_cast<double>(hist[t]);
        const double mean_bg = sum_bg / weight_bg;
        const double mean_fg = (sum_all - sum_bg) / weight_fg;
        const double diff = mean_bg - mean_fg;
        const double between_var = weight_bg * weight_fg * diff * diff;
        if (between_var > max_var) {
            max_var = between_var;
            best_thresh = static_cast<std::uint8_t>(t);
        }
    }
    return best_thresh;
}

// Records per-stage wall time into a map; deterministic order when printed.
class StageTimer {
public:
    StageTimer(std::map<std::string, double>& out, std::string name)
        : out_(out), name_(std::move(name)), start_(std::chrono::steady_clock::now()) {}
    ~StageTimer() { stop(); }

    // Records the elapsed time once; safe to call before copying the map.
    void stop() {
        if (stopped_) {
            return;
        }
        stopped_ = true;
        const auto end = std::chrono::steady_clock::now();
        out_[name_] += std::chrono::duration<double, std::milli>(end - start_).count();
    }
    StageTimer(const StageTimer&) = delete;
    StageTimer& operator=(const StageTimer&) = delete;

private:
    std::map<std::string, double>& out_;
    std::string name_;
    std::chrono::steady_clock::time_point start_;
    bool stopped_{false};
};

void report_progress(const ProgressCallback& cb, double val) {
    if (cb) {
        cb(std::clamp(val, 0.0, 1.0));
    }
}

[[nodiscard]] bool is_cancelled(const std::atomic<bool>* cancel_flag) noexcept {
    return cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Stage-2 engine: perceptual palette (Lab), continuous coverage fields and
// sub-pixel contours (ADR 0003 / 0004). Binary pixel-frontier walking and the
// relax_pixel_contour heuristic are gone from these two modes.
// ---------------------------------------------------------------------------

namespace {

// Nearest-palette label for every pixel (-1 for transparent). The exact-color
// fast path covers ~all pixels of flat art, so Lab math runs only on the
// anti-aliased fringe.
[[nodiscard]] std::vector<std::int32_t> assign_labels(
    const ImageBuffer& image, const std::vector<detail::ColorCluster>& palette,
    std::vector<detail::Lab>& lab_out) {
    const std::size_t count =
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height());
    std::vector<std::int32_t> labels(count, -1);
    lab_out.assign(count, detail::Lab{});
    const auto& data = image.data();
    for (std::size_t i = 0; i < count; ++i) {
        if (data[i * 4U + 3U] < 128U) {
            continue;
        }
        const core::Color px{data[i * 4U + 0U], data[i * 4U + 1U], data[i * 4U + 2U], 255};
        std::int32_t best = -1;
        for (std::size_t c = 0; c < palette.size(); ++c) {
            if (palette[c].rgb.r == px.r && palette[c].rgb.g == px.g &&
                palette[c].rgb.b == px.b) {
                best = static_cast<std::int32_t>(c);
                break;
            }
        }
        if (best < 0) {
            lab_out[i] = detail::rgb_to_lab(px);
            double best_d = std::numeric_limits<double>::max();
            for (std::size_t c = 0; c < palette.size(); ++c) {
                const double d = detail::delta_e(lab_out[i], palette[c].lab);
                if (d < best_d) {
                    best_d = d;
                    best = static_cast<std::int32_t>(c);
                }
            }
        } else {
            lab_out[i] = palette[static_cast<std::size_t>(best)].lab;
        }
        labels[i] = best;
    }
    return labels;
}

// Spatial anti-aliasing detection: a cluster whose pixels sit between two
// other clusters (most of them touch both neighbours) is a fringe, not a
// color. This is what stops an AA ring from covering the artwork.
[[nodiscard]] bool is_fringe_cluster(const std::vector<std::int32_t>& labels,
                                     std::uint32_t width, std::uint32_t height,
                                     std::int32_t target, double max_share,
                                     const std::vector<detail::ColorCluster>& palette,
                                     double max_delta_e) {
    const std::size_t count = static_cast<std::size_t>(width) * height;
    std::size_t own = 0;
    std::size_t bridging = 0;
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * width + x;
            if (labels[i] != target) {
                continue;
            }
            ++own;
            bool left_other = false;
            bool right_other = false;
            if (x > 0 && labels[i - 1U] >= 0 && labels[i - 1U] != target) {
                left_other = true;
            }
            if (x + 1U < width && labels[i + 1U] >= 0 && labels[i + 1U] != target) {
                right_other = true;
            }
            if (y > 0 && labels[i - width] >= 0 && labels[i - width] != target) {
                left_other = true;
            }
            if (y + 1U < height && labels[i + width] >= 0 && labels[i + width] != target) {
                right_other = true;
            }
            if (left_other && right_other) {
                ++bridging;
            }
        }
    }
    if (own == 0) {
        return false;
    }
    const double share = static_cast<double>(own) / static_cast<double>(count);
    if (share > max_share) {
        return false;  // too large to be a fringe
    }
    if (static_cast<double>(bridging) / static_cast<double>(own) < 0.5) {
        return false;  // not mostly between two other colors
    }
    // Perceptual proximity: a real anti-aliasing fringe is always close to one
    // of its parent colors. A designed gap (white ring around a star) is far
    // from every other cluster and must survive.
    double nearest = std::numeric_limits<double>::max();
    for (std::size_t c = 0; c < palette.size(); ++c) {
        if (static_cast<std::int32_t>(c) == target) {
            continue;
        }
        nearest = std::min(nearest, detail::delta_e(palette[c].lab,
                                                    palette[static_cast<std::size_t>(target)].lab));
    }
    return nearest <= max_delta_e;
}

// Coverage fields for every active palette color in a single pass: pixel Lab
// is computed at most once, so the cost is pixels x colors, not per color.
// An anti-aliased pixel is a blend of its two nearest palette colours, so each
// of those two takes the share given by the other's distance and every other
// colour stays 0 there: the 0.5 iso-contour then sits on the perceptual colour
// boundary instead of snapping to the nearest-label pixel grid, which used to
// fatten every thin line by half a pixel on each side.
// `labels` indexes the full palette; `active_of` maps a palette index to its
// field (-1 = dropped cluster, no field emitted for it).
[[nodiscard]] std::vector<detail::CoverageField> build_coverage_fields(
    const ImageBuffer& image, const std::vector<std::int32_t>& labels,
    const std::vector<detail::Lab>& lab_cache,
    const std::vector<detail::ColorCluster>& palette,
    const std::vector<std::int32_t>& active_of) {
    const std::size_t count =
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height());
    std::size_t active_count = 0;
    for (const std::int32_t a : active_of) {
        if (a >= 0) {
            ++active_count;
        }
    }
    std::vector<detail::CoverageField> fields(active_count);
    for (auto& f : fields) {
        f.width = image.width();
        f.height = image.height();
        f.value.assign(count, 0.0F);
    }
    const auto& data = image.data();
    // The blend only applies to a real anti-aliased edge: the pixel's two nearest
    // palette colours must be far apart. Otherwise (two shades of the same
    // colour, e.g. noise inside a fringe) the pixel belongs entirely to its
    // nearest cluster — splitting it there fragments the field into
    // sub-min-area islands and the whole region disappears from the trace.
    constexpr double kBlendMinDeltaE = 20.0;
    const auto emit = [&](std::size_t palette_index, std::size_t pixel, double value) {
        const std::int32_t field = active_of[palette_index];
        if (field >= 0) {
            fields[static_cast<std::size_t>(field)].value[pixel] = static_cast<float>(value);
        }
    };
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t label = labels[i];
        if (label < 0) {
            continue;  // transparent: no colour owns this pixel
        }
        // Exact-colour fast path covers ~all pixels of flat art: the pixel
        // belongs entirely to its own cluster, no Lab math needed.
        if (data[i * 4U + 0U] == palette[static_cast<std::size_t>(label)].rgb.r &&
            data[i * 4U + 1U] == palette[static_cast<std::size_t>(label)].rgb.g &&
            data[i * 4U + 2U] == palette[static_cast<std::size_t>(label)].rgb.b) {
            emit(static_cast<std::size_t>(label), i, 1.0);
            continue;
        }
        // Two nearest palette colours: the blend model.
        double d1 = std::numeric_limits<double>::max();
        double d2 = std::numeric_limits<double>::max();
        std::size_t c1 = 0;
        std::size_t c2 = 0;
        for (std::size_t c = 0; c < palette.size(); ++c) {
            const double d = detail::delta_e(lab_cache[i], palette[c].lab);
            if (d < d1) {
                d2 = d1;
                c2 = c1;
                d1 = d;
                c1 = c;
            } else if (d < d2) {
                d2 = d;
                c2 = c;
            }
        }
        const double sum = d1 + d2;
        if (!(sum > 1e-9)) {
            emit(c1, i, 1.0);
            continue;
        }
        // Only split the pixel when its two parents are genuinely different
        // colours; near-identical parents (fringe noise inside one colour)
        // take the nearest one whole so the region stays solid.
        if (c1 == c2 || detail::delta_e(palette[c1].lab, palette[c2].lab) < kBlendMinDeltaE) {
            emit(c1, i, 1.0);
            continue;
        }
        emit(c2, i, d1 / sum);
        emit(c1, i, d2 / sum);
    }
    return fields;
}

// Background cluster detection: colors that dominate the image border are the
// background. A full-bleed background with a subtle gradient covers several
// perceptually close clusters, so every cluster within the merge threshold of
// the dominant border color is dropped as well.
[[nodiscard]] std::vector<std::size_t> detect_background_clusters(
    const ImageBuffer& image, const std::vector<detail::ColorCluster>& palette,
    double merge_delta_e) {
    std::vector<std::size_t> result;
    if (palette.empty()) {
        return result;
    }
    const std::uint32_t w = image.width();
    const std::uint32_t h = image.height();
    // The four 5x5 corners define the background (same estimator the quality
    // report uses), so rounded artwork that touches the borders is safe.
    std::vector<std::uint64_t> border_hits(palette.size(), 0);
    const auto& data = image.data();
    const std::uint32_t k = std::min<std::uint32_t>(5U, std::min(w, h));
    const std::uint32_t corners[4][2] = {{0, 0}, {w - k, 0}, {0, h - k}, {w - k, h - k}};
    auto hit = [&](std::size_t i) {
        if (data[i * 4U + 3U] < 128U) {
            return;  // transparent corner pixels carry no background colour
        }
        const core::Color px{data[i * 4U + 0U], data[i * 4U + 1U], data[i * 4U + 2U], 255};
        const detail::Lab lab = detail::rgb_to_lab(px);
        std::size_t best = 0;
        double best_d = std::numeric_limits<double>::max();
        for (std::size_t c = 0; c < palette.size(); ++c) {
            const double d = detail::delta_e(lab, palette[c].lab);
            if (d < best_d) {
                best_d = d;
                best = c;
            }
        }
        ++border_hits[best];
    };
    std::size_t corner_pixels = 0;
    for (const auto& c : corners) {
        for (std::uint32_t dy = 0; dy < k; ++dy) {
            for (std::uint32_t dx = 0; dx < k; ++dx) {
                const std::size_t idx = (static_cast<std::size_t>(c[1] + dy) * w) + c[0] + dx;
                if (data[idx * 4U + 3U] < 128U) {
                    continue;
                }
                hit(idx);
                ++corner_pixels;
            }
        }
    }
    if (corner_pixels == 0) {
        return result;
    }
    std::size_t dominant = palette.size();
    for (std::size_t c = 0; c < palette.size(); ++c) {
        if (static_cast<double>(border_hits[c]) / static_cast<double>(corner_pixels) >= 0.6) {
            dominant = c;
            break;
        }
    }
    if (dominant == palette.size()) {
        return result;
    }
    result.push_back(dominant);
    for (std::size_t c = 0; c < palette.size(); ++c) {
        if (c == dominant) {
            continue;
        }
        if (detail::delta_e(palette[c].lab, palette[dominant].lab) <= merge_delta_e) {
            result.push_back(c);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Curve fitting with an automatic tolerance search (ADR 0005): the tolerance
// that yields the fewest nodes while the measured deviation from the original
// sub-pixel contour stays inside the error budget.
// ---------------------------------------------------------------------------

[[nodiscard]] double point_segment_distance(core::Point p, core::Point a,
                                           core::Point b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 1e-12) {
        return std::sqrt((p.x - a.x) * (p.x - a.x) + (p.y - a.y) * (p.y - a.y));
    }
    double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
    t = std::clamp(t, 0.0, 1.0);
    const double px = a.x + t * dx;
    const double py = a.y + t * dy;
    return std::sqrt((p.x - px) * (p.x - px) + (p.y - py) * (p.y - py));
}

[[nodiscard]] double loop_distance(core::Point p, const std::vector<core::Point>& loop) noexcept {
    double best = std::numeric_limits<double>::max();
    const std::size_t n = loop.size();
    for (std::size_t i = 0; i < n; ++i) {
        best = std::min(best, point_segment_distance(p, loop[i], loop[(i + 1U) % n]));
    }
    return best;
}

// Maximum distance between the fitted path (sampled) and the original contour.
// Stops as soon as the limit is exceeded: candidates that break the budget are
// rejected without measuring the whole path. The closing segment of a closed
// subpath (from the last drawn point back to the subpath start) is measured
// too, so the seam of a closed contour is held to the same budget as every
// other segment.
[[nodiscard]] double path_deviation(const core::PathData& path,
                                    const std::vector<core::Point>& loop,
                                    double limit = std::numeric_limits<double>::max()) {
    double worst = 0.0;
    auto check = [&](core::Point p) noexcept -> bool {
        worst = std::max(worst, loop_distance(p, loop));
        return worst <= limit;
    };
    core::Point current{0.0, 0.0};
    core::Point start{0.0, 0.0};
    core::Point c1{0.0, 0.0};
    core::Point c2{0.0, 0.0};
    bool have_subpath = false;
    for (const auto& seg : path.segments()) {
        switch (seg.command) {
            case core::PathCommand::MoveTo:
                if (have_subpath) {
                    for (int s = 1; s <= 12; ++s) {
                        const double t = static_cast<double>(s) / 12.0;
                        if (!check({current.x + (start.x - current.x) * t,
                                    current.y + (start.y - current.y) * t})) {
                            return worst;
                        }
                    }
                }
                current = seg.p1;
                start = seg.p1;
                have_subpath = true;
                if (!check(current)) {
                    return worst;
                }
                break;
            case core::PathCommand::LineTo:
                for (int s = 1; s <= 12; ++s) {
                    const double t = static_cast<double>(s) / 12.0;
                    if (!check({current.x + (seg.p1.x - current.x) * t,
                                current.y + (seg.p1.y - current.y) * t})) {
                        return worst;
                    }
                }
                current = seg.p1;
                break;
            case core::PathCommand::CubicTo: {
                c1 = seg.p1;
                c2 = seg.p2;
                const core::Point end = seg.p3;
                for (int s = 1; s <= 16; ++s) {
                    const double t = static_cast<double>(s) / 16.0;
                    const double u = 1.0 - t;
                    const core::Point p{
                        current.x * u * u * u + 3.0 * c1.x * u * u * t + 3.0 * c2.x * u * t * t +
                            end.x * t * t * t,
                        current.y * u * u * u + 3.0 * c1.y * u * u * t + 3.0 * c2.y * u * t * t +
                            end.y * t * t * t};
                    if (!check(p)) {
                        return worst;
                    }
                }
                current = end;
                break;
            }
            case core::PathCommand::QuadTo:
                break;
            case core::PathCommand::Close:
                for (int s = 1; s <= 12; ++s) {
                    const double t = static_cast<double>(s) / 12.0;
                    if (!check({current.x + (start.x - current.x) * t,
                                current.y + (start.y - current.y) * t})) {
                        return worst;
                    }
                }
                have_subpath = false;
                break;
        }
    }
    if (have_subpath) {
        for (int s = 1; s <= 12; ++s) {
            const double t = static_cast<double>(s) / 12.0;
            if (!check({current.x + (start.x - current.x) * t,
                        current.y + (start.y - current.y) * t})) {
                return worst;
            }
        }
    }
    return worst;
}

// Canonical primitive -> path emission (spec §5.3.2): fixed start point and
// winding independent of the ring's orientation, so both sides of a shared
// layer boundary emit bitwise identical segments even when ring alignment
// did not group them. RectGeometry corner radii are ignored (the detector
// only returns sharp rects); the deviation gate in the caller protects us.
[[nodiscard]] core::PathData primitive_to_path(const geom::DetectedPrimitive& prim) {
    core::PathData path;
    if (const auto* rect = std::get_if<core::RectGeometry>(&prim)) {
        path.move_to({rect->x, rect->y});
        path.line_to({rect->x + rect->width, rect->y});
        path.line_to({rect->x + rect->width, rect->y + rect->height});
        path.line_to({rect->x, rect->y + rect->height});
    } else if (const auto* ell = std::get_if<core::EllipseGeometry>(&prim)) {
        constexpr double kKappa = 0.5522847498307936;
        const double kx = ell->rx * kKappa;
        const double ky = ell->ry * kKappa;
        const core::Point east{ell->cx + ell->rx, ell->cy};
        const core::Point south{ell->cx, ell->cy + ell->ry};
        const core::Point west{ell->cx - ell->rx, ell->cy};
        const core::Point north{ell->cx, ell->cy - ell->ry};
        path.move_to(east);
        path.cubic_to({east.x, east.y + ky}, {south.x + kx, south.y}, south);
        path.cubic_to({south.x - kx, south.y}, {west.x, west.y + ky}, west);
        path.cubic_to({west.x, west.y - ky}, {north.x - kx, north.y}, north);
        path.cubic_to({north.x + kx, north.y}, {east.x, east.y - ky}, east);
    }
    path.close();
    return path;
}

// Fits one loop: relative despeckle, then the tolerance search. The result is
// the candidate with the fewest nodes whose measured deviation stays within
// the budget; if none qualifies, the most faithful candidate is returned.
// The loop is stripped of its duplicated closing vertex before fitting; shared
// boundaries across layers are made bitwise identical by the caller
// (align_complementary_loops), which is what keeps double-drawn anti-aliased
// edges from punching faint holes.
[[nodiscard]] core::Expected<core::PathData> fit_loop_with_search(
    const std::vector<core::Point>& loop, const TraceOptions& options, double min_area,
    std::size_t& nodes_out, bool& dropped_out) {
    dropped_out = false;
    const double budget = std::max(0.05, options.bezier_max_error);
    if (loop.size() < 3) {
        dropped_out = true;
        return core::PathData{};
    }
    std::vector<core::Point> ring = loop;
    while (ring.size() > 1U && ring.front().x == ring.back().x && ring.front().y == ring.back().y) {
        ring.pop_back();
    }
    if (ring.size() < 3 || std::abs(geom::signed_polygon_area(ring)) < min_area) {
        dropped_out = true;
        return core::PathData{};
    }
    // Clean rects/ellipses become exact primitives (4 lines / 4 cubics),
    // still gated by the same measured-deviation budget as the Bézier search.
    if (options.detect_primitives) {
        if (const auto prim = geom::detect_primitive(ring, budget)) {
            core::PathData prim_path = primitive_to_path(*prim);
            if (path_deviation(prim_path, ring, budget) <= budget * 0.75) {
                nodes_out = prim_path.node_count();
                return prim_path;
            }
        }
    }
    // The RDP tolerance and the Bezier fit error share the budget: for each
    // candidate tolerance the fit gets the remainder, so their sum stays inside
    // the budget. The search then picks the largest tolerance (fewest nodes)
    // whose MEASURED deviation against the original contour still qualifies.
    const double candidates[] = {budget * 0.9, budget * 0.6, budget * 0.35, budget * 0.2,
                                 budget * 0.1, budget * 0.05};
    core::PathData best;
    std::size_t best_nodes = 0;
    double best_deviation = 0.0;
    bool found_qualified = false;
    bool have_fallback = false;
    for (const double eps : candidates) {
        const auto simplified = geom::simplify_rdp(ring, eps, true);
        if (simplified.size() < 3) {
            continue;
        }
        geom::BezierFitOptions fit_opts;
        fit_opts.max_error = std::max(0.02, budget - eps);
        fit_opts.corner_angle_deg = options.corner_angle_deg;
        auto bez_res = geom::fit_bezier(simplified, true, fit_opts);
        if (!bez_res) {
            return core::Unexpected(bez_res.error());
        }
        const double deviation = path_deviation(*bez_res, ring, budget);
        const std::size_t nodes = bez_res->node_count();
        if (deviation <= budget) {
            if (!found_qualified || nodes < best_nodes) {
                best = std::move(*bez_res);
                best_nodes = nodes;
                best_deviation = deviation;
                found_qualified = true;
            }
            continue;
        }
        if (!found_qualified) {
            // The budget-bounded call above early-exits at the first sample
            // over budget, so its return value is only a lower bound on the
            // real deviation. Ranking fallback candidates by that lower bound
            // picks the curve that blows up LAST, not the most faithful one
            // (observed: a clean stadium ring emitted with a cubic bulging 3.6
            // px sideways because it first exceeded the budget with 1.26).
            // Measure the exact deviation before comparing fallbacks.
            const double full_deviation = path_deviation(*bez_res, ring);
            if (!have_fallback || full_deviation < best_deviation) {
                // Fallback: the most faithful candidate when none qualifies, so a
                // hard loop is approximated instead of silently dropped.
                best = std::move(*bez_res);
                best_nodes = nodes;
                best_deviation = full_deviation;
                have_fallback = true;
            }
        }
    }
    if (best_nodes == 0) {
        return core::PathData{};
    }
    nodes_out = best_nodes;
    return best;
}

// ---------------------------------------------------------------------------
// "Preservar tracos" (D1 item 10): bands of nearly constant width become a
// centerline path with stroke-width instead of a double contour. Width is
// measured with a distance transform over the band; the coefficient of
// variation of the widths decides (default threshold 5 %).
// ---------------------------------------------------------------------------

[[nodiscard]] std::vector<float> interior_distance(const std::vector<std::uint8_t>& mask,
                                                   std::uint32_t width, std::uint32_t height) {
    // Two-pass chamfer distance to the nearest background pixel, clamped so the
    // band interior reads ~width/2.
    const float inf = std::numeric_limits<float>::max();
    std::vector<float> dist(mask.size(), inf);
    auto at = [&](std::int64_t x, std::int64_t y) -> float& {
        return dist[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
    };
    for (std::size_t i = 0; i < mask.size(); ++i) {
        if (mask[i] != 0) {
            dist[i] = (mask[i] != 0) ? 0.0F : dist[i];
        }
    }
    // distance to background: invert the mask into the transform
    std::vector<std::uint8_t> bg(mask.size(), 0);
    for (std::size_t i = 0; i < mask.size(); ++i) {
        bg[i] = (mask[i] != 0) ? 0U : 1U;
    }
    for (std::size_t i = 0; i < mask.size(); ++i) {
        dist[i] = inf;
    }
    // forward
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            if (bg[static_cast<std::size_t>(y) * width + x] != 0) {
                at(x, y) = 0.0F;
                continue;
            }
            float best = at(x, y);
            if (x > 0) best = std::min(best, at(x - 1, y) + 1.0F);
            if (y > 0) best = std::min(best, at(x, y - 1) + 1.0F);
            if (x > 0 && y > 0) best = std::min(best, at(x - 1, y - 1) + 1.41421356F);
            if (x + 1 < width && y > 0) best = std::min(best, at(x + 1, y - 1) + 1.41421356F);
            at(x, y) = best;
        }
    }
    // backward
    for (std::int64_t y = static_cast<std::int64_t>(height) - 1; y >= 0; --y) {
        for (std::int64_t x = static_cast<std::int64_t>(width) - 1; x >= 0; --x) {
            if (at(x, y) == 0.0F) {
                continue;
            }
            float best = at(x, y);
            if (x + 1 < static_cast<std::int64_t>(width)) best = std::min(best, at(x + 1, y) + 1.0F);
            if (y + 1 < static_cast<std::int64_t>(height)) best = std::min(best, at(x, y + 1) + 1.0F);
            if (x + 1 < static_cast<std::int64_t>(width) && y + 1 < static_cast<std::int64_t>(height)) {
                best = std::min(best, at(x + 1, y + 1) + 1.41421356F);
            }
            if (x > 0 && y + 1 < static_cast<std::int64_t>(height)) {
                best = std::min(best, at(x - 1, y + 1) + 1.41421356F);
            }
            at(x, y) = best;
        }
    }
    return dist;
}

struct StrokeAnalysis {
    bool usable{false};
    double width_px{0.0};
    double variation{1.0};
    std::vector<detail::SkeletonPolyline> centerlines;
};

// Decides whether the foreground is a band of (nearly) constant width and, if
// so, returns its centerlines and the mean width.
[[nodiscard]] StrokeAnalysis analyze_stroke_band(const detail::CoverageField& coverage,
                                                 const TraceOptions& options,
                                                 const std::atomic<bool>* cancel_flag) {
    StrokeAnalysis out;
    const std::uint32_t w = coverage.width;
    const std::uint32_t h = coverage.height;
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(w) * h, 0);
    for (std::size_t i = 0; i < mask.size(); ++i) {
        mask[i] = (coverage.value[i] >= 0.5F) ? 1U : 0U;
    }
    auto lines_res = detail::extract_centerlines(mask, w, h, cancel_flag);
    if (!lines_res || lines_res->empty()) {
        return out;
    }
    // The thinned skeleton fragments into many short polylines; chain them by
    // nearest endpoints (within a couple of band widths) so the centerline is a
    // small number of continuous curves instead of hundreds of fragments.
    {
        std::vector<detail::SkeletonPolyline> raw = std::move(*lines_res);
        std::sort(raw.begin(), raw.end(), [](const detail::SkeletonPolyline& a,
                                             const detail::SkeletonPolyline& b) {
            return a.points.size() > b.points.size();
        });
        raw.erase(std::remove_if(raw.begin(), raw.end(),
                                 [](const detail::SkeletonPolyline& l) {
                                     return l.points.size() < 6U;
                                 }),
                  raw.end());
        if (raw.empty()) {
            return out;
        }
        std::vector<detail::SkeletonPolyline> chains;
        chains.push_back(std::move(raw.front()));
        std::vector<bool> used(raw.size(), false);
        used[0] = true;
        bool extended = true;
        while (extended) {
            extended = false;
            auto& chain = chains.back();
            if (chain.points.empty()) {
                break;
            }
            const core::Point head = chain.points.front();
            const core::Point tail = chain.points.back();
            double best_d = std::numeric_limits<double>::max();
            std::size_t best_i = 0;
            int best_end = 0;  // 0 = append at tail, 1 = prepend at head
            for (std::size_t i = 0; i < raw.size(); ++i) {
                if (used[i]) {
                    continue;
                }
                const auto& cand = raw[i].points;
                const double d_tail = std::hypot(cand.front().x - tail.x, cand.front().y - tail.y);
                if (d_tail < best_d) {
                    best_d = d_tail;
                    best_i = i;
                    best_end = 0;
                }
                const double d_head = std::hypot(cand.back().x - head.x, cand.back().y - head.y);
                if (d_head < best_d) {
                    best_d = d_head;
                    best_i = i;
                    best_end = 1;
                }
            }
            const double limit = std::max(8.0, 2.0 * out.width_px);
            if (best_d <= limit && best_i < raw.size()) {
                used[best_i] = true;
                auto pts = std::move(raw[best_i].points);
                if (best_end == 0) {
                    chain.points.insert(chain.points.end(), pts.begin(), pts.end());
                } else {
                    chain.points.insert(chain.points.begin(), pts.rbegin(), pts.rend());
                }
                extended = true;
            }
        }
        lines_res = std::move(chains);
    }
    const std::vector<float> dist = interior_distance(mask, w, h);
    // Width samples along the skeleton: 2 x distance to the boundary.
    std::vector<double> widths;
    for (const auto& line : *lines_res) {
        for (const auto& p : line.points) {
            const std::int64_t x = static_cast<std::int64_t>(std::lround(p.x));
            const std::int64_t y = static_cast<std::int64_t>(std::lround(p.y));
            if (x < 0 || y < 0 || x >= static_cast<std::int64_t>(w) ||
                y >= static_cast<std::int64_t>(h)) {
                continue;
            }
            const double d = static_cast<double>(
                dist[static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)]);
            if (d > 0.5) {
                widths.push_back(2.0 * d);
            }
        }
    }
    if (widths.size() < 8) {
        return out;
    }
    double sum = 0.0;
    for (const double v : widths) {
        sum += v;
    }
    const double mean = sum / static_cast<double>(widths.size());
    if (mean <= 1.0) {
        return out;
    }
    double var = 0.0;
    for (const double v : widths) {
        var += (v - mean) * (v - mean);
    }
    var /= static_cast<double>(widths.size());
    const double cv = std::sqrt(var) / mean;
    out.variation = cv;
    out.width_px = mean;
    out.centerlines = std::move(*lines_res);
    out.usable = options.preserve_strokes && cv <= options.stroke_width_variation;
    return out;
}

// ---------------------------------------------------------------------------
// Complementary coverage rings: aligning the seam between two layers that
// share a boundary (e.g. a hole in one layer and the disc filling it in the
// other). The two fields produce the same iso-contour vertices (identical
// marching-squares crossings, possibly in reverse order and traversed the
// other way round). If each layer is fitted independently from its own phase,
// the shared edge is drawn twice with slightly different cubics; the two
// anti-aliased edges then sum to less than full coverage and the seam shows
// through as a faint arc-shaped hole that a strict (50% coverage) reference
// metric reports as a huge boundary deviation.
//
// This pass detects rings that are cyclic shifts/reversals of each other
// (identical multiset of sub-pixel vertices, compared on a 1/4096 px grid) and
// snaps every member onto the first member bitwise. The fitted cubics then
// coincide exactly, the identical anti-aliased edges compose instead of
// punching through, and no loop that has no complement is re-phased.
// ---------------------------------------------------------------------------

[[nodiscard]] std::int64_t quantize_coord(double v) noexcept {
    return static_cast<std::int64_t>(std::llround(v * 4096.0));
}

[[nodiscard]] std::vector<std::int64_t> ring_signature(const std::vector<core::Point>& ring) {
    std::vector<std::int64_t> key;
    key.reserve(ring.size() * 2U);
    for (const auto& p : ring) {
        key.push_back(quantize_coord(p.x));
        key.push_back(quantize_coord(p.y));
    }
    std::sort(key.begin(), key.end());
    return key;
}

[[nodiscard]] double point_to_segment_distance(core::Point p, core::Point a, core::Point b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len_sq = dx * dx + dy * dy;
    double t = 0.0;
    if (len_sq > 1e-12) {
        t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq, 0.0, 1.0);
    }
    const double px = a.x + t * dx - p.x;
    const double py = a.y + t * dy - p.y;
    return std::sqrt(px * px + py * py);
}

// Symmetric sampled distance between two rings (subsampled): max over sampled
// points of A of the distance to polyline B, and vice versa.
[[nodiscard]] double rings_symmetric_distance(const std::vector<core::Point>& a,
                                              const std::vector<core::Point>& b) {
    const auto one_way = [](const std::vector<core::Point>& from, const std::vector<core::Point>& to) {
        double worst = 0.0;
        const std::size_t stride = std::max<std::size_t>(1, from.size() / 48U);
        for (std::size_t i = 0; i < from.size(); i += stride) {
            double best = std::numeric_limits<double>::infinity();
            for (std::size_t j = 0; j < to.size(); ++j) {
                best = std::min(best, point_to_segment_distance(from[i], to[j],
                                                                to[(j + 1) % to.size()]));
            }
            worst = std::max(worst, best);
        }
        return worst;
    };
    return std::max(one_way(a, b), one_way(b, a));
}

// Aligns complementary rings onto a common reference ring (the first in the
// input) so they become bitwise identical. Loops whose ring has no complement
// are left untouched apart from stripping the duplicated closing vertex.
// layer_of (when sized like loops) enables a proximity pass: complementary
// rings from different fields often carry different marching-squares vertices
// along the same boundary (crossings at complementary parameters), so exact
// signature grouping misses them and the two independent fits open hairline
// seam cracks (fase-13: mascot Hausdorff@50 pinned by one such crack). Rings
// from different layers whose bboxes/areas match and whose sampled symmetric
// distance is <= 1 px are snapped onto the earlier ring bitwise.
void align_complementary_loops(std::vector<std::vector<core::Point>>& loops,
                               const std::vector<std::size_t>& layer_of = {},
                               std::size_t first_fg_layer = 0) {
    const std::size_t n = loops.size();
    if (n == 0) {
        return;
    }
    // Strip duplicated closing vertices (marching squares duplicates the seed).
    std::vector<std::vector<core::Point>> rings(n);
    std::vector<std::vector<std::int64_t>> keys(n);
    for (std::size_t i = 0; i < n; ++i) {
        rings[i] = loops[i];
        while (rings[i].size() > 1U && rings[i].front().x == rings[i].back().x &&
               rings[i].front().y == rings[i].back().y) {
            rings[i].pop_back();
        }
        if (rings[i].size() >= 3) {
            keys[i] = ring_signature(rings[i]);
        }
    }
    // Group identical multisets; every member of a group is a cyclic rotation
    // and/or reversal of the reference member.
    std::map<std::vector<std::int64_t>, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < n; ++i) {
        if (!keys[i].empty()) {
            groups[keys[i]].push_back(i);
        }
    }
    // Group reference = first member in extraction order (deterministic). Each
    // other member adopts the reference ring bitwise, oriented like the
    // reference: downstream fits then emit identical cubics for all of them.
    for (const auto& [key, members] : groups) {
        if (members.size() < 2) {
            continue;
        }
        const std::size_t reference = members.front();
        const std::vector<core::Point>& ref_ring = rings[reference];
        const std::size_t m = ref_ring.size();
        for (std::size_t mi = 1; mi < members.size(); ++mi) {
            const std::size_t i = members[mi];
            const std::vector<core::Point> reversed(rings[i].rbegin(), rings[i].rend());
            const std::vector<core::Point>* candidates[2] = {&rings[i], &reversed};
            bool aligned = false;
            for (const std::vector<core::Point>* cand : candidates) {
                if (aligned) {
                    break;
                }
                for (std::size_t shift = 0; shift < m; ++shift) {
                    bool match = true;
                    for (std::size_t k = 0; k < m; ++k) {
                        const core::Point a = (*cand)[(shift + k) % m];
                        if (quantize_coord(a.x) != quantize_coord(ref_ring[k].x) ||
                            quantize_coord(a.y) != quantize_coord(ref_ring[k].y)) {
                            match = false;
                            break;
                        }
                    }
                    if (match) {
                        rings[i] = ref_ring;  // adopt the reference vertices bitwise
                        aligned = true;
                        break;
                    }
                }
            }
        }
    }
    // Proximity pass (different layers only): snap near-identical rings onto
    // the earliest representative, oriented by signed-area opposition.
    if (layer_of.size() == n) {
        struct RepInfo {
            double min_x{};
            double max_x{};
            double min_y{};
            double max_y{};
            double area{};
        };
        const auto info_of = [](const std::vector<core::Point>& ring) {
            RepInfo info;
            info.min_x = info.max_x = ring[0].x;
            info.min_y = info.max_y = ring[0].y;
            for (const core::Point& p : ring) {
                info.min_x = std::min(info.min_x, p.x);
                info.max_x = std::max(info.max_x, p.x);
                info.min_y = std::min(info.min_y, p.y);
                info.max_y = std::max(info.max_y, p.y);
            }
            info.area = geom::signed_polygon_area(ring);
            return info;
        };
        std::vector<RepInfo> infos(n);
        for (std::size_t i = 0; i < n; ++i) {
            if (rings[i].size() >= 3) {
                infos[i] = info_of(rings[i]);
            }
        }
        const std::vector<std::vector<core::Point>> orig = rings;
        std::vector<std::size_t> reps;
        for (std::size_t i = 0; i < n; ++i) {
            if (orig[i].size() < 3) {
                continue;
            }
            bool adopted = false;
            for (const std::size_t r : reps) {
                if (layer_of[r] == layer_of[i]) {
                    continue;
                }
                const RepInfo& a = infos[r];
                const RepInfo& b = infos[i];
                if (std::abs((a.max_x - a.min_x) - (b.max_x - b.min_x)) > 2.0 ||
                    std::abs((a.max_y - a.min_y) - (b.max_y - b.min_y)) > 2.0 ||
                    std::abs(std::abs(a.area) - std::abs(b.area)) > 0.06 * std::abs(a.area) + 2.0) {
                    continue;
                }
                if (rings_symmetric_distance(orig[i], orig[r]) > 2.0) {
                    continue;
                }
                // Complementary rings traverse the shared boundary in opposite
                // directions: same signed-area sign means reverse the reference.
                const bool same_sign = (a.area > 0.0) == (b.area > 0.0);
                if (same_sign) {
                    rings[i] = std::vector<core::Point>(orig[r].rbegin(), orig[r].rend());
                } else {
                    rings[i] = orig[r];
                }
                adopted = true;
                break;
            }
            if (!adopted) {
                reps.push_back(i);
            }
        }
    }
    // Partial-boundary snap: shared stretches that are only PART of a ring
    // (an ear's base against a black outline band) cannot whole-ring match,
    // yet the two independent fits open 1 px seam cracks along them — the
    // residual Hausdorff@50 maxima (logo 119.6 px from a single crack pixel
    // deep inside a filled region). Any vertex within 1.0 px of another
    // layer's ring snaps onto its projection there, so the fits coincide
    // along shared stretches and the anti-aliased edges compose to full
    // coverage. Projections are computed against the pre-snap rings.
    if (layer_of.size() == n) {
        struct BBox {
            double min_x{};
            double max_x{};
            double min_y{};
            double max_y{};
        };
        const auto bbox_of = [](const std::vector<core::Point>& ring) {
            BBox b{ring[0].x, ring[0].x, ring[0].y, ring[0].y};
            for (const core::Point& p : ring) {
                b.min_x = std::min(b.min_x, p.x);
                b.max_x = std::max(b.max_x, p.x);
                b.min_y = std::min(b.min_y, p.y);
                b.max_y = std::max(b.max_y, p.y);
            }
            return b;
        };
        const auto nearest_on_ring = [](core::Point p, const std::vector<core::Point>& ring,
                                        core::Point& out) {
            double best_sq = std::numeric_limits<double>::infinity();
            out = ring[0];
            const std::size_t m = ring.size();
            for (std::size_t j = 0; j < m; ++j) {
                const core::Point a = ring[j];
                const core::Point b = ring[(j + 1) % m];
                const double dx = b.x - a.x;
                const double dy = b.y - a.y;
                const double len_sq = dx * dx + dy * dy;
                double t = 0.0;
                if (len_sq > 1e-12) {
                    t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq, 0.0, 1.0);
                }
                const core::Point q{a.x + t * dx, a.y + t * dy};
                const double d_sq = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y);
                if (d_sq < best_sq) {
                    best_sq = d_sq;
                    out = q;
                }
            }
            return std::sqrt(best_sq);
        };
        const std::vector<std::vector<core::Point>> orig = rings;
        std::vector<BBox> boxes(n);
        for (std::size_t i = 0; i < n; ++i) {
            if (orig[i].size() >= 3) {
                boxes[i] = bbox_of(orig[i]);
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (orig[i].size() < 3) {
                continue;
            }
            for (std::size_t j = 0; j < n; ++j) {
                if (i == j || orig[j].size() < 3 || layer_of[i] == layer_of[j] ||
                    layer_of[i] < first_fg_layer || layer_of[j] < first_fg_layer) {
                    continue;
                }
                const BBox& a = boxes[i];
                const BBox& b = boxes[j];
                if (b.max_x < a.min_x - 1.0 || b.min_x > a.max_x + 1.0 ||
                    b.max_y < a.min_y - 1.0 || b.min_y > a.max_y + 1.0) {
                    continue;
                }
                // Loop-start vertices get a wider threshold: independent fits
                // diverge most at the seam where each ring's first cubic
                // begins (fase-13 logo_color crack at a teal loop start).
                for (std::size_t vi = 0; vi < rings[i].size(); ++vi) {
                    core::Point proj;
                    const double limit = vi == 0 ? 1.5 : 1.0;
                    if (nearest_on_ring(rings[i][vi], orig[j], proj) <= limit) {
                        rings[i][vi] = proj;
                    }
                }
            }
        }
    }
    loops = std::move(rings);
}

// Fits sub-pixel loops into a single compound path using the automatic
// tolerance search (ADR 0005): each loop independently uses the largest
// simplification tolerance that keeps its measured deviation inside the error
// budget, so the output has the fewest nodes that still respects the budget.
[[nodiscard]] core::Expected<core::PathData> fit_loops(
    const std::vector<std::vector<core::Point>>& loops, const TraceOptions& options,
    std::size_t& nodes_out, std::size_t& removed_out, double min_area) {
    core::PathData path;
    std::size_t nodes = 0;
    std::size_t removed = 0;
    for (const auto& loop : loops) {
        std::size_t loop_nodes = 0;
        bool dropped = false;
        auto fit_res = fit_loop_with_search(loop, options, min_area, loop_nodes, dropped);
        if (!fit_res) {
            return core::Unexpected(fit_res.error());
        }
        if (dropped || fit_res->empty()) {
            ++removed;
            continue;
        }
        nodes += loop_nodes;
        for (const auto& seg : fit_res->segments()) {
            path.add_segment(seg);
        }
    }
    nodes_out = nodes;
    removed_out = removed;
    return path;
}

}  // namespace

}  // namespace

core::Expected<TraceResult> trace_monochrome(const ImageBuffer& image, const TraceOptions& options,
                                             const std::atomic<bool>* cancel_flag,
                                             const ProgressCallback& progress,
                                             std::chrono::steady_clock::time_point start_time) {
    report_progress(progress, 0.05);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }
    std::map<std::string, double> stage_ms;

    // Two-cluster perceptual palette from the luminance threshold: foreground
    // is the dark side (options.foreground_color), background the mean of the
    // rest, so coverage interpolation is perceptual on both sides.
    const std::vector<std::uint8_t> lum = image.to_luminance();
    const std::uint8_t thresh =
        options.auto_threshold ? compute_otsu_threshold(lum) : options.threshold;
    detail::Lab dark_lab{0.0, 0.0, 0.0};
    detail::Lab light_lab{100.0, 0.0, 0.0};
    {
        // Accumulate linear RGB means per side (one Lab conversion each) instead
        // of converting every pixel: same cluster centres, ~20x less work.
        double dr = 0.0;
        double dg = 0.0;
        double db = 0.0;
        double lr = 0.0;
        double lg = 0.0;
        double lb = 0.0;
        double dw = 0.0;
        double lw = 0.0;
        const auto& data = image.data();
        for (std::size_t i = 0; i < lum.size(); ++i) {
            const std::size_t p = i * 4U;
            const bool dark = (lum[i] <= thresh) != options.invert;
            if (dark) {
                dr += static_cast<double>(data[p + 0U]);
                dg += static_cast<double>(data[p + 1U]);
                db += static_cast<double>(data[p + 2U]);
                dw += 1.0;
            } else {
                lr += static_cast<double>(data[p + 0U]);
                lg += static_cast<double>(data[p + 1U]);
                lb += static_cast<double>(data[p + 2U]);
                lw += 1.0;
            }
        }
        if (dw > 0.0) {
            const core::Color mean{static_cast<std::uint8_t>(std::lround(dr / dw)),
                                   static_cast<std::uint8_t>(std::lround(dg / dw)),
                                   static_cast<std::uint8_t>(std::lround(db / dw)), 255};
            dark_lab = detail::rgb_to_lab(mean);
        }
        if (lw > 0.0) {
            const core::Color mean{static_cast<std::uint8_t>(std::lround(lr / lw)),
                                   static_cast<std::uint8_t>(std::lround(lg / lw)),
                                   static_cast<std::uint8_t>(std::lround(lb / lw)), 255};
            light_lab = detail::rgb_to_lab(mean);
        }
    }
    std::vector<detail::ColorCluster> palette(2);
    palette[0].lab = dark_lab;
    palette[0].rgb = options.foreground_color;
    palette[0].pixels = 1;
    palette[1].lab = light_lab;
    palette[1].rgb = detail::lab_to_rgb(light_lab);
    palette[1].pixels = 1;

    std::vector<detail::Lab> lab_cache;
    std::vector<std::int32_t> labels;
    {
        StageTimer timer(stage_ms, "labels");
        labels = assign_labels(image, palette, lab_cache);
    }
    detail::CoverageField field;
    {
        StageTimer timer(stage_ms, "coverage");
        // Both clusters are active: identity mapping palette index -> field.
        const std::vector<std::int32_t> mono_active{0, 1};
        auto fields = build_coverage_fields(image, labels, lab_cache, palette, mono_active);
        field = std::move(fields.front());
    }
    labels.clear();
    labels.shrink_to_fit();
    lab_cache.clear();
    lab_cache.shrink_to_fit();
    report_progress(progress, 0.45);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    std::vector<std::vector<core::Point>> loops;
    {
        StageTimer timer(stage_ms, "contours");
        loops = detail::marching_squares(field, 0.5F, cancel_flag);
    }
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    // Despeckle area is relative to the image area (ADR: relative despeckle).
    const double area_total =
        static_cast<double>(image.width()) * static_cast<double>(image.height());
    const double min_area = std::max(6.0, area_total * 0.00005);
    std::size_t nodes = 0;
    std::size_t removed = 0;
    core::PathData combined;

    // "Preservar tracos" (D1 item 10): a band of nearly constant width becomes a
    // centerline stroke, which is smaller and stays editable as a stroke.
    StrokeAnalysis stroke;
    if (options.preserve_strokes) {
        StageTimer timer(stage_ms, "stroke_analysis");
        stroke = analyze_stroke_band(field, options, cancel_flag);
    }
    // The coverage field is dead once the contours AND the stroke band are
    // extracted: release it before the fitting stage so the peak stays flat.
    // It must outlive analyze_stroke_band(), which reads coverage.value[0..w*h)
    // — clearing it earlier read out of bounds on the emptied vector.
    field.value.clear();
    field.value.shrink_to_fit();
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    bool emitted_stroke = false;
    if (stroke.usable && !stroke.centerlines.empty()) {
        // The centerline may drift by a fraction of the band width without
        // moving the rendered boundary, so the budget scales with the width.
        StageTimer timer(stage_ms, "geometry");
        const double width = std::max(2.0, stroke.width_px);
        const double budget = std::max(0.5, width * 0.15);
        const double candidates[] = {width * 0.5, width * 0.3, width * 0.15, width * 0.08,
                                     width * 0.04};
        geom::BezierFitOptions fit_opts;
        fit_opts.corner_angle_deg = options.corner_angle_deg;
        std::size_t chosen_nodes = 0;
        core::PathData chosen_path;
        for (const double eps : candidates) {
            core::PathData candidate;
            std::size_t candidate_nodes = 0;
            bool ok = true;
            for (const auto& line : stroke.centerlines) {
                const auto simplified = geom::simplify_rdp(line.points, eps, line.closed);
                if (simplified.size() < 2) {
                    continue;
                }
                fit_opts.max_error = std::max(0.05, budget - eps * 0.5);
                auto bez_res = geom::fit_bezier(simplified, line.closed, fit_opts);
                if (!bez_res) {
                    ok = false;
                    break;
                }
                if (path_deviation(*bez_res, line.points, budget) > budget) {
                    ok = false;
                    break;
                }
                candidate_nodes += bez_res->node_count();
                for (const auto& seg : bez_res->segments()) {
                    candidate.add_segment(seg);
                }
            }
            if (!ok || candidate.empty()) {
                continue;
            }
            if (chosen_path.empty() || candidate_nodes < chosen_nodes) {
                chosen_nodes = candidate_nodes;
                chosen_path = std::move(candidate);
            }
        }
        if (!chosen_path.empty()) {
            nodes = chosen_nodes;
            combined = std::move(chosen_path);
            emitted_stroke = true;
        }
    }
    struct EmittedShape {
        std::string name;
        core::PathData geometry;
        bool stroke{false};
    };
    std::vector<EmittedShape> pending;
    if (emitted_stroke) {
        if (!combined.empty()) {
            pending.push_back({"Traco", std::move(combined), true});
        }
    } else if (options.separate_shapes) {
        StageTimer timer(stage_ms, "geometry");
        const auto comps = sort_reading_order(split_loops_into_components(loops));
        for (const auto& comp : comps) {
            if (nodes >= options.max_nodes) {
                break;
            }
            core::PathData comp_path;
            std::size_t comp_nodes = 0;
            for (const auto& loop : comp.loops) {
                std::size_t loop_nodes = 0;
                bool dropped = false;
                auto fit_res = fit_loop_with_search(loop, options, min_area, loop_nodes, dropped);
                if (!fit_res) {
                    return core::Unexpected(fit_res.error());
                }
                if (dropped || fit_res->empty()) {
                    ++removed;
                    continue;
                }
                comp_nodes += loop_nodes;
                for (const auto& seg : fit_res->segments()) {
                    comp_path.add_segment(seg);
                }
            }
            if (comp_path.empty()) {
                continue;
            }
            // Whole-or-nothing per component (color semantics): a component
            // that does not fit is dropped instead of emitted partially —
            // skipping only its hole loop would turn a ring into a disk.
            if (nodes + comp_nodes > options.max_nodes) {
                continue;
            }
            nodes += comp_nodes;
            pending.push_back({"", std::move(comp_path), false});
        }
        if (pending.size() == 1) {
            pending[0].name = "Contorno";
        } else {
            for (std::size_t i = 0; i < pending.size(); ++i) {
                pending[i].name = "Forma " + std::to_string(i + 1);
            }
        }
    } else {
        StageTimer timer(stage_ms, "geometry");
        auto fit_res = fit_loops(loops, options, nodes, removed, min_area);
        if (!fit_res) {
            return core::Unexpected(fit_res.error());
        }
        if (!fit_res->empty()) {
            pending.push_back({"Contorno", std::move(*fit_res), false});
        }
    }

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    for (auto& shape : pending) {
        core::SceneObject obj;
        obj.name = shape.name;
        if (shape.stroke) {
            obj.style.fill = core::NoPaint{};
            obj.style.stroke = options.foreground_color;
            obj.style.stroke_width = stroke.width_px;
            obj.style.stroke_linecap = core::LineCap::Round;
            obj.style.stroke_linejoin = core::LineJoin::Round;
        } else {
            obj.style.fill = options.foreground_color;
            obj.style.stroke = core::NoPaint{};
            obj.style.fill_rule = core::FillRule::EvenOdd;
        }
        obj.geometry = std::move(shape.geometry);
        auto add_res = result.document.add_object(std::move(obj));
        if (!add_res) {
            return core::Unexpected(add_res.error());
        }
    }
    if (!pending.empty()) {
        result.stats.path_count = pending.size();
        result.stats.color_count = 1;
    }

    result.stats.node_count = nodes;
    result.stats.speckles_removed = removed;
    result.stats.stage_ms = stage_ms;
    const auto end_time = std::chrono::steady_clock::now();
    result.stats.elapsed_ms =
        std::chrono::duration<double, std::milli>(end_time - start_time).count();
    report_progress(progress, 1.0);
    return result;
}

core::Expected<TraceResult> trace_color(const ImageBuffer& image, const TraceOptions& options,
                                        const std::atomic<bool>* cancel_flag,
                                        const ProgressCallback& progress,
                                        std::chrono::steady_clock::time_point start_time) {
    report_progress(progress, 0.05);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }
    std::map<std::string, double> stage_ms;

    std::vector<std::uint8_t> denoised;
    {
        StageTimer timer(stage_ms, "denoise");
        denoised = detail::denoise_rgba(image, options.denoise_strength);
    }
    report_progress(progress, 0.15);

    // 1. Perceptual palette in Lab (ADR 0003).
    const std::size_t pixel_count =
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height());
    std::vector<core::Color> pixels(pixel_count);
    for (std::size_t i = 0; i < pixel_count; ++i) {
        pixels[i] = core::Color{denoised[i * 4U + 0U], denoised[i * 4U + 1U],
                                denoised[i * 4U + 2U], denoised[i * 4U + 3U]};
    }
    std::vector<detail::ColorCluster> palette;
    {
        StageTimer timer(stage_ms, "quantize");
        palette = detail::quantize_lab(pixels.data(), pixel_count,
                                      options.auto_colors ? options.max_colors * 4U
                                                          : options.max_colors,
                                      options.merge_delta_e, options.min_color_fraction,
                                      cancel_flag);
    }
    report_progress(progress, 0.35);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    // 2. Label pixels, then decide which clusters survive: spatial AA fringes
    //    and the border background are dropped, everything else stays.
    std::vector<detail::Lab> lab_cache;
    std::vector<std::int32_t> labels;
    {
        StageTimer timer(stage_ms, "labels");
        labels = assign_labels(image, palette, lab_cache);
    }
    std::vector<bool> dropped(palette.size(), false);
    const double phantom_delta_e = std::clamp(options.merge_delta_e * 0.3, 1.0, 6.0);
    for (std::size_t c = 0; c < palette.size(); ++c) {
        if (is_fringe_cluster(labels, image.width(), image.height(),
                              static_cast<std::int32_t>(c), 0.10, palette, phantom_delta_e)) {
            dropped[c] = true;
        }
    }
    std::vector<std::size_t> bg_clusters;
    // The border background is dropped only when the user asked for it: the
    // presets want it gone (discard_background) and the "Ignore white
    // background" checkbox / --ignore-white-bg / --keep-background flags set
    // the final word. The flag used to be parsed but never read here, so
    // unchecking the box (or --keep-background) silently did nothing.
    if (options.discard_background && options.ignore_white_bg) {
        bg_clusters = detect_background_clusters(image, palette, options.merge_delta_e);
        for (const std::size_t bg : bg_clusters) {
            dropped[bg] = true;
        }
    }

    // Active (surviving) clusters with remapped labels: coverage never
    // considers dropped colors, so a discarded background cannot be claimed
    // by the surviving layers.
    std::vector<detail::ColorCluster> active;
    std::vector<std::int32_t> remap(palette.size(), -1);
    for (std::size_t c = 0; c < palette.size(); ++c) {
        if (dropped[c]) {
            continue;
        }
        remap[c] = static_cast<std::int32_t>(active.size());
        active.push_back(palette[c]);
    }

    // 3. Coverage fields for the active colors in a single pass.
    std::vector<detail::CoverageField> fields;
    {
        StageTimer timer(stage_ms, "coverage");
        // Full-palette labels so a pixel blends against its two nearest colours
        // (including dropped ones): `remap` maps palette index -> field index.
        fields = build_coverage_fields(image, labels, lab_cache, palette, remap);
    }

    // 3b. Interior islands of discarded background colors (eye whites, letter
    // counters): the border background is dropped as a layer, but islands of
    // that same color enclosed by artwork must survive as bottom layers or
    // they become transparent holes (fase-13: mascot Hausdorff@50 = 64 px from
    // pupil boundaries floating inside missing eye whites). A loop belongs to
    // an island when the background coverage inside it is high (centroid /
    // bbox-center sampling); the outer artwork boundary has low coverage
    // inside and is discarded with the background.
    struct BgLayerLoops {
        std::size_t palette_index{0};
        std::vector<std::vector<core::Point>> loops;
    };
    std::vector<BgLayerLoops> bg_layers;
    for (const std::size_t bg : bg_clusters) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        std::vector<detail::ColorCluster> bg_palette{palette[bg]};
        bg_palette.insert(bg_palette.end(), active.begin(), active.end());
        std::vector<std::int32_t> bg_labels(labels.size(), -1);
        for (std::size_t i = 0; i < labels.size(); ++i) {
            const std::int32_t l = labels[i];
            if (l == static_cast<std::int32_t>(bg)) {
                bg_labels[i] = 0;
            } else if (l >= 0 && remap[static_cast<std::size_t>(l)] >= 0) {
                bg_labels[i] = remap[static_cast<std::size_t>(l)] + 1;
            }
        }
        // Every bg_palette entry keeps a field here (index 0 is the background
        // colour itself), so the mapping is the identity.
        std::vector<std::int32_t> bg_active(bg_palette.size());
        for (std::size_t i = 0; i < bg_active.size(); ++i) {
            bg_active[i] = static_cast<std::int32_t>(i);
        }
        auto bg_fields = build_coverage_fields(image, bg_labels, lab_cache, bg_palette, bg_active);
        auto all_loops = detail::marching_squares(bg_fields[0], 0.5F, cancel_flag);
        std::vector<std::vector<core::Point>> kept;
        for (auto& loop : all_loops) {
            if (loop.size() < 3) {
                continue;
            }
            double lo_x = loop[0].x;
            double hi_x = loop[0].x;
            double lo_y = loop[0].y;
            double hi_y = loop[0].y;
            for (const core::Point& p : loop) {
                lo_x = std::min(lo_x, p.x);
                hi_x = std::max(hi_x, p.x);
                lo_y = std::min(lo_y, p.y);
                hi_y = std::max(hi_y, p.y);
            }
            // Loops touching the canvas border are the outer background
            // boundary, never islands.
            const bool touches_border =
                lo_x <= -0.25 || lo_y <= -0.25 ||
                hi_x >= static_cast<double>(image.width()) - 0.75 ||
                hi_y >= static_cast<double>(image.height()) - 0.75;
            if (touches_border) {
                continue;
            }
            // Island iff the mean background coverage over the loop interior
            // is high. Point samples fail twice over: the centroid of an eye
            // white sits on its pupil, and the outer artwork loop's probes can
            // land in an eye. A coarse interior grid avoids both.
            const auto point_in_loop = [&](double px, double py) {
                bool inside = false;
                for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
                    const core::Point& a = loop[i];
                    const core::Point& b = loop[j];
                    if ((a.y > py) != (b.y > py) &&
                        px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x) {
                        inside = !inside;
                    }
                }
                return inside;
            };
            const double step_x = std::max(2.0, (hi_x - lo_x) / 24.0);
            const double step_y = std::max(2.0, (hi_y - lo_y) / 24.0);
            double field_sum = 0.0;
            std::size_t samples = 0;
            for (double py = lo_y + step_y * 0.5; py < hi_y; py += step_y) {
                for (double px = lo_x + step_x * 0.5; px < hi_x; px += step_x) {
                    if (!point_in_loop(px, py)) {
                        continue;
                    }
                    const auto xi = static_cast<std::uint32_t>(std::clamp(px, 0.0,
                                                                          static_cast<double>(image.width() - 1)));
                    const auto yi = static_cast<std::uint32_t>(std::clamp(py, 0.0,
                                                                          static_cast<double>(image.height() - 1)));
                    field_sum += static_cast<double>(bg_fields[0].at(xi, yi));
                    ++samples;
                }
            }
            if (samples > 0 && field_sum / static_cast<double>(samples) > 0.5) {
                kept.push_back(std::move(loop));
            }
        }
        if (!kept.empty()) {
            bg_layers.push_back(BgLayerLoops{bg, std::move(kept)});
        }
    }
    labels.clear();
    labels.shrink_to_fit();
    lab_cache.clear();
    lab_cache.shrink_to_fit();
    report_progress(progress, 0.5);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    const double area_total = w * h;
    const double min_area = std::max(6.0, area_total * 0.00005);

    // Deterministic order: most frequent active color first, then color hex.
    std::vector<std::size_t> order(active.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (active[a].pixels != active[b].pixels) {
            return active[a].pixels > active[b].pixels;
        }
        return active[a].rgb.to_hex() < active[b].rgb.to_hex();
    });

    // 4a. Sub-pixel contours for every active color first, so complementary
    // rings (a boundary shared by two layers) can be aligned before fitting.
    std::vector<std::vector<std::vector<core::Point>>> loops_per_layer(order.size());
    for (std::size_t oi = 0; oi < order.size(); ++oi) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        const std::size_t color_index = order[oi];
        {
            StageTimer timer(stage_ms, "contours");
            loops_per_layer[oi] = detail::marching_squares(fields[color_index], 0.5F, cancel_flag);
        }
        // Release this color's coverage field before fitting: the next color
        // reuses the memory instead of peaking with all fields alive.
        fields[color_index].value.clear();
        fields[color_index].value.shrink_to_fit();
    }
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }
    // Combined layer list: interior background islands first (bottom),
    // then active colors in coverage order. Background islands sit under
    // everything else, so pupils/outlines drawn later cover their centers.
    struct CombinedLayer {
        core::Color color;
        std::vector<std::vector<core::Point>> loops;
    };
    std::vector<CombinedLayer> layers;
    // The dominant background cluster's RGB is the mean of everything assigned
    // to it (including near-white artwork tints); interior islands must take
    // the actual border color or they render tinted (fase-13: gradient-text
    // counters filled light blue-gray instead of white).
    core::Color border_color = core::Color::white();
    {
        std::uint64_t sr = 0;
        std::uint64_t sg = 0;
        std::uint64_t sb = 0;
        std::uint64_t count = 0;
        const auto& data = image.data();
        const std::uint32_t k = std::min<std::uint32_t>(5U, std::min(image.width(), image.height()));
        const std::uint32_t corners[4][2] = {{0, 0},
                                             {image.width() - k, 0},
                                             {0, image.height() - k},
                                             {image.width() - k, image.height() - k}};
        for (const auto& c : corners) {
            for (std::uint32_t dy = 0; dy < k; ++dy) {
                for (std::uint32_t dx = 0; dx < k; ++dx) {
                    const std::size_t idx =
                        (static_cast<std::size_t>(c[1] + dy) * image.width()) + c[0] + dx;
                    if (data[idx * 4U + 3U] < 128U) {
                        continue;
                    }
                    sr += data[idx * 4U + 0U];
                    sg += data[idx * 4U + 1U];
                    sb += data[idx * 4U + 2U];
                    ++count;
                }
            }
        }
        if (count > 0) {
            border_color = {static_cast<std::uint8_t>((sr + count / 2) / count),
                            static_cast<std::uint8_t>((sg + count / 2) / count),
                            static_cast<std::uint8_t>((sb + count / 2) / count), 255};
        }
    }
    for (auto& bg_layer : bg_layers) {
        const core::Color col = (!bg_clusters.empty() && bg_layer.palette_index == bg_clusters.front())
                                     ? border_color
                                     : palette[bg_layer.palette_index].rgb;
        layers.push_back(CombinedLayer{col, std::move(bg_layer.loops)});
    }
    for (std::size_t oi = 0; oi < order.size(); ++oi) {
        layers.push_back(CombinedLayer{active[order[oi]].rgb, std::move(loops_per_layer[oi])});
    }

    // 5a. Shared boundaries must be fitted bitwise-identically in every layer
    // that contains them, otherwise double-drawn anti-aliased edges compose to
    // less than full coverage and the seam shows through.
    {
        std::vector<std::vector<core::Point>> all;
        std::vector<std::size_t> all_layers;
        for (std::size_t li = 0; li < layers.size(); ++li) {
            for (const auto& loop : layers[li].loops) {
                all.push_back(loop);
                all_layers.push_back(li);
            }
        }
        align_complementary_loops(all, all_layers, bg_layers.size());
        std::size_t k = 0;
        for (std::size_t oi = 0; oi < layers.size(); ++oi) {
            for (std::size_t li = 0; li < layers[oi].loops.size(); ++li, ++k) {
                layers[oi].loops[li] = std::move(all[k]);
            }
        }
    }

    StageTimer geometry_timer(stage_ms, "geometry");
    std::size_t total_nodes = 0;
    for (std::size_t oi = 0; oi < layers.size(); ++oi) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        if (total_nodes >= options.max_nodes) {
            break;
        }
        const core::Color col = layers[oi].color;

        // 5. Fit the aligned rings: one compound path per connected
        // component inside the colour folder (one per colour when
        // separation is off). Tolerances stay uniform here — the seam
        // invariant needs bitwise-identical shared boundaries.
        std::vector<std::vector<core::Point>> loops = std::move(layers[oi].loops);
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        std::vector<std::vector<std::vector<core::Point>>> comp_groups;
        if (options.separate_shapes) {
            for (const auto& comp : sort_reading_order(split_loops_into_components(loops))) {
                comp_groups.push_back(comp.loops);
            }
        } else {
            comp_groups.push_back(std::move(loops));
        }
        core::ObjectId folder{};
        std::size_t emitted_in_layer = 0;
        for (const auto& group_loops : comp_groups) {
            if (total_nodes >= options.max_nodes) {
                break;
            }
            std::size_t nodes = 0;
            std::size_t removed = 0;
            auto fit_res = fit_loops(group_loops, options, nodes, removed, min_area);
            if (!fit_res) {
                return core::Unexpected(fit_res.error());
            }
            if (fit_res->empty()) {
                continue;
            }
            if (total_nodes + nodes > options.max_nodes) {
                break;
            }
            total_nodes += nodes;
            if (!folder.is_valid()) {
                core::SceneObject grp;
                grp.name = "Preenchimento " + col.to_hex();
                grp.geometry = core::GroupGeometry{};
                auto grp_res = result.document.add_object(std::move(grp));
                if (!grp_res) {
                    return core::Unexpected(grp_res.error());
                }
                folder = *grp_res;
            }
            core::SceneObject path_obj;
            path_obj.name = comp_groups.size() == 1
                                ? "camada " + std::to_string(oi)
                                : "Forma " + std::to_string(emitted_in_layer + 1);
            path_obj.style.fill = col;
            path_obj.style.stroke = core::NoPaint{};
            path_obj.style.fill_rule = core::FillRule::EvenOdd;
            path_obj.geometry = *fit_res;
            auto add_res = result.document.add_object(std::move(path_obj), folder);
            if (!add_res) {
                return core::Unexpected(add_res.error());
            }
            ++emitted_in_layer;
            ++result.stats.path_count;
        }
        if (emitted_in_layer > 0) {
            ++result.stats.color_count;
        }

        if (!layers.empty()) {
            report_progress(progress, 0.5 + 0.45 * (static_cast<double>(oi + 1) /
                                                    static_cast<double>(layers.size())));
        }
    }

    geometry_timer.stop();
    result.stats.node_count = total_nodes;
    result.stats.stage_ms = stage_ms;
    const auto end_time = std::chrono::steady_clock::now();
    result.stats.elapsed_ms =
        std::chrono::duration<double, std::milli>(end_time - start_time).count();
    report_progress(progress, 1.0);
    return result;
}
core::Expected<TraceResult> trace_pixel_art(const ImageBuffer& image, const TraceOptions& options,
                                            const std::atomic<bool>* cancel_flag,
                                            const ProgressCallback& progress,
                                            std::chrono::steady_clock::time_point start_time) {
    report_progress(progress, 0.05);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    const std::uint32_t scale =
        (options.pixel_scale >= 1U) ? options.pixel_scale : detail::detect_pixel_scale(image);

    auto grid_res = detail::downsample_grid(image, scale);
    if (!grid_res) {
        return core::Unexpected(grid_res.error());
    }
    ImageBuffer grid = std::move(*grid_res);
    double unit_scale = static_cast<double>(scale);

    if (options.pixel_scale2x) {
        auto s2x_res = detail::apply_scale2x(grid);
        if (!s2x_res) {
            return core::Unexpected(s2x_res.error());
        }
        grid = std::move(*s2x_res);
        unit_scale *= 0.5;
    }

    report_progress(progress, 0.35);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    const auto color_groups = detail::extract_merged_rects(grid, unit_scale, cancel_flag);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    report_progress(progress, 0.70);

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    std::size_t rect_count = 0;
    for (std::size_t g = 0; g < color_groups.size(); ++g) {
        const auto& grp_data = color_groups[g];
        core::SceneObject grp;
        grp.name = "color_" + grp_data.color.to_hex();
        grp.geometry = core::GroupGeometry{};
        auto grp_res = result.document.add_object(std::move(grp));
        if (!grp_res) {
            return core::Unexpected(grp_res.error());
        }

        for (std::size_t r = 0; r < grp_data.rects.size(); ++r) {
            if (rect_count * 4U >= options.max_nodes) {
                break;
            }
            core::SceneObject rect_obj;
            rect_obj.name = "px_" + std::to_string(rect_count);
            rect_obj.style.fill = grp_data.color;
            rect_obj.style.stroke = core::NoPaint{};
            rect_obj.style.shape_rendering_crisp = true;
            rect_obj.geometry = grp_data.rects[r];
            auto add_res = result.document.add_object(std::move(rect_obj), *grp_res);
            if (!add_res) {
                return core::Unexpected(add_res.error());
            }
            ++rect_count;
        }
    }

    result.stats.path_count = rect_count;
    result.stats.node_count = rect_count * 4U;
    result.stats.color_count = color_groups.size();
    const auto end_time = std::chrono::steady_clock::now();
    result.stats.elapsed_ms =
        std::chrono::duration<double, std::milli>(end_time - start_time).count();
    report_progress(progress, 1.0);
    return result;
}

core::Expected<TraceResult> trace_centerline(const ImageBuffer& image, const TraceOptions& options,
                                             const std::atomic<bool>* cancel_flag,
                                             const ProgressCallback& progress,
                                             std::chrono::steady_clock::time_point start_time) {
    report_progress(progress, 0.05);
    const std::vector<std::uint8_t> lum = image.to_luminance();
    const std::uint8_t thresh =
        options.auto_threshold ? compute_otsu_threshold(lum) : options.threshold;

    std::vector<std::uint8_t> mask(lum.size(), 0);
    for (std::size_t i = 0; i < lum.size(); ++i) {
        const bool is_dark = (lum[i] <= thresh);
        mask[i] = (options.invert ? !is_dark : is_dark) ? 1U : 0U;
    }

    report_progress(progress, 0.25);
    const std::size_t speckles =
        detail::remove_small_speckles(mask, image.width(), image.height(), options.min_speckle_area);

    auto lines_res =
        detail::extract_centerlines(std::move(mask), image.width(), image.height(), cancel_flag);
    if (!lines_res) {
        return core::Unexpected(lines_res.error());
    }
    report_progress(progress, 0.65);

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    core::PathData combined;
    geom::BezierFitOptions fit_opts;
    fit_opts.max_error = options.bezier_max_error;
    fit_opts.corner_angle_deg = options.corner_angle_deg;

    std::size_t total_nodes = 0;
    for (const auto& poly : *lines_res) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        const auto simplified = geom::simplify_rdp(poly.points, options.rdp_epsilon, poly.closed);
        if (simplified.size() < 2) {
            continue;
        }
        auto bez_res = geom::fit_bezier(simplified, poly.closed, fit_opts);
        if (!bez_res) {
            return core::Unexpected(bez_res.error());
        }
        const std::size_t seg_nodes = bez_res->node_count();
        if (total_nodes + seg_nodes > options.max_nodes) {
            break;
        }
        total_nodes += seg_nodes;
        for (const auto& seg : bez_res->segments()) {
            combined.add_segment(seg);
        }
    }

    if (!combined.empty()) {
        core::SceneObject obj;
        obj.name = "trace_centerline";
        obj.style.fill = core::NoPaint{};
        obj.style.stroke = options.foreground_color;
        obj.style.stroke_width = options.stroke_width;
        obj.style.stroke_linecap = core::LineCap::Round;
        obj.style.stroke_linejoin = core::LineJoin::Round;
        obj.geometry = std::move(combined);
        auto add_res = result.document.add_object(std::move(obj));
        if (!add_res) {
            return core::Unexpected(add_res.error());
        }
        result.stats.path_count = 1;
        result.stats.color_count = 1;
    }

    result.stats.node_count = total_nodes;
    result.stats.speckles_removed = speckles;
    const auto end_time = std::chrono::steady_clock::now();
    result.stats.elapsed_ms =
        std::chrono::duration<double, std::milli>(end_time - start_time).count();
    report_progress(progress, 1.0);
    return result;
}


TraceOptions TraceOptions::from_preset(TracePreset preset) noexcept {
    TraceOptions opts;
    opts.preset = preset;
    switch (preset) {
        case TracePreset::Logo:
            opts.min_speckle_area = 6;
            opts.rdp_epsilon = 0.75;
            opts.bezier_max_error = 1.2;
            opts.corner_angle_deg = 55.0;
            opts.merge_delta_e = 12.0;
            opts.min_color_fraction = 0.1;
            opts.discard_background = true;
            break;
        case TracePreset::Icon:
            opts.min_speckle_area = 4;
            opts.rdp_epsilon = 0.5;
            opts.bezier_max_error = 0.8;
            opts.corner_angle_deg = 50.0;
            opts.merge_delta_e = 10.0;
            opts.min_color_fraction = 0.05;
            opts.discard_background = true;
            break;
        case TracePreset::Sprite:
            // Pixel art emits crisp merged rectangles and never consults
            // rdp_epsilon / bezier_max_error, so the preset must not zero them:
            // doing so poisoned every other mode when the user switched the mode
            // combo away from PixelArt (budget 0.05 → fallback fits everywhere).
            opts.mode = TraceMode::PixelArt;
            opts.min_speckle_area = 0;
            break;
        case TracePreset::Sketch:
            opts.min_speckle_area = 8;
            opts.rdp_epsilon = 1.0;
            opts.bezier_max_error = 1.8;
            opts.corner_angle_deg = 65.0;
            opts.merge_delta_e = 16.0;
            opts.min_color_fraction = 0.2;
            opts.discard_background = true;
            break;
        case TracePreset::Custom:
            break;
    }
    return opts;
}

namespace {

// Crops the document page to the union of the root children's bounds with a
// 16 px margin. Geometry is untouched: the viewBox offset carries the crop.
void fit_document_page(core::Document& doc) {
    constexpr double kMargin = 16.0;
    const auto* root = doc.find_object(doc.root_id());
    if (root == nullptr) {
        return;
    }
    const auto* grp = std::get_if<core::GroupGeometry>(&root->geometry);
    if (grp == nullptr || grp->children.empty()) {
        return;
    }
    double min_x = std::numeric_limits<double>::max();
    double min_y = std::numeric_limits<double>::max();
    double max_x = std::numeric_limits<double>::lowest();
    double max_y = std::numeric_limits<double>::lowest();
    for (const core::ObjectId child : grp->children) {
        const core::Rect b = doc.object_bounds(child);
        min_x = std::min(min_x, b.x);
        min_y = std::min(min_y, b.y);
        max_x = std::max(max_x, b.right());
        max_y = std::max(max_y, b.bottom());
    }
    const double w = max_x - min_x + 2.0 * kMargin;
    const double h = max_y - min_y + 2.0 * kMargin;
    doc.set_dimensions(w, h,
                       core::ViewBox{min_x - kMargin, min_y - kMargin, w, h});
}

}  // namespace

core::Expected<TraceResult> trace_image(const ImageBuffer& image, const TraceOptions& options,
                                        const std::atomic<bool>* cancel_flag,
                                        const ProgressCallback& progress) {
    if (image.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Input image is empty"});
    }
    const auto start_time = std::chrono::steady_clock::now();

    const auto finish = [&options](core::Expected<TraceResult> res)
        -> core::Expected<TraceResult> {
        if (res.has_value() && options.fit_page_to_content) {
            fit_document_page(res->document);
        }
        return res;
    };
    switch (options.mode) {
        case TraceMode::Monochrome:
            return finish(trace_monochrome(image, options, cancel_flag, progress, start_time));
        case TraceMode::Color:
            return finish(trace_color(image, options, cancel_flag, progress, start_time));
        case TraceMode::PixelArt:
            return finish(trace_pixel_art(image, options, cancel_flag, progress, start_time));
        case TraceMode::Centerline:
            return finish(trace_centerline(image, options, cancel_flag, progress, start_time));
    }
    return finish(
        core::Unexpected(core::Error{core::ErrorCode::InvalidArgument, "Unknown trace mode"}));
}

core::Expected<std::vector<TraceResult>> trace_spritesheet(
    const ImageBuffer& sheet, const TraceOptions& options, const std::atomic<bool>* cancel_flag,
    const ProgressCallback& progress) {
    if (sheet.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Input spritesheet is empty"});
    }
    report_progress(progress, 0.05);

    auto frames_res = detail::detect_sprite_frames(sheet, cancel_flag);
    if (!frames_res) {
        return core::Unexpected(frames_res.error());
    }

    std::vector<TraceResult> results;
    results.reserve(frames_res->size());

    TraceOptions frame_opts = options;
    frame_opts.mode = TraceMode::PixelArt;

    const std::size_t count = frames_res->size();
    for (std::size_t i = 0; i < count; ++i) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        auto crop_res = detail::crop_image(sheet, (*frames_res)[i]);
        if (!crop_res) {
            return core::Unexpected(crop_res.error());
        }
        auto traced = trace_image(*crop_res, frame_opts, cancel_flag);
        if (!traced) {
            return core::Unexpected(traced.error());
        }
        results.push_back(std::move(*traced));
        report_progress(progress, 0.1 + 0.9 * (static_cast<double>(i + 1) / static_cast<double>(count)));
    }

    report_progress(progress, 1.0);
    return results;
}

}  // namespace ichnos::trace
