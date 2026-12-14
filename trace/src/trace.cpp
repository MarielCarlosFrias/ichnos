#include "ichnos/trace/trace.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "centerline.hpp"
#include "contour.hpp"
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

core::Expected<TraceResult> trace_monochrome(const ImageBuffer& image, const TraceOptions& options,
                                             const std::atomic<bool>* cancel_flag,
                                             const ProgressCallback& progress,
                                             std::chrono::steady_clock::time_point start_time) {
    report_progress(progress, 0.05);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    std::map<std::string, double> stage_ms;
    const std::vector<std::uint8_t> lum = image.to_luminance();
    const std::uint8_t thresh =
        options.auto_threshold ? compute_otsu_threshold(lum) : options.threshold;

    std::vector<std::uint8_t> mask(lum.size(), 0);
    for (std::size_t i = 0; i < lum.size(); ++i) {
        const bool is_dark = (lum[i] <= thresh);
        mask[i] = (options.invert ? !is_dark : is_dark) ? 1U : 0U;
    }

    report_progress(progress, 0.25);
    if (is_cancelled(cancel_flag)) {
        return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
    }

    std::size_t speckles = 0;
    {
        StageTimer timer(stage_ms, "despeckle");
        speckles = detail::remove_small_speckles(mask, image.width(), image.height(),
                                                 options.min_speckle_area);
    }

    report_progress(progress, 0.45);
    std::vector<std::vector<core::Point>> contours;
    {
        StageTimer timer(stage_ms, "contours");
        auto contours_res = detail::extract_contours(mask, image.width(), image.height(), cancel_flag);
        if (!contours_res) {
            return core::Unexpected(contours_res.error());
        }
        contours = std::move(*contours_res);
    }
    report_progress(progress, 0.65);

    core::PathData combined;
    geom::BezierFitOptions fit_opts;
    fit_opts.max_error = options.bezier_max_error;
    fit_opts.corner_angle_deg = options.corner_angle_deg;

    std::size_t total_nodes = 0;
    const std::size_t total_contours = contours.size();
    for (std::size_t i = 0; i < total_contours; ++i) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        const auto& poly = contours[i];
        const auto relaxed = detail::relax_pixel_contour(poly, 2);
        const auto simplified = geom::simplify_rdp(relaxed, options.rdp_epsilon, true);
        if (simplified.size() < 3) {
            continue;
        }
        auto bez_res = geom::fit_bezier(simplified, true, fit_opts);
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

        if (total_contours > 0 && (i % 16U == 0U)) {
            report_progress(progress,
                            0.65 + 0.30 * (static_cast<double>(i) / static_cast<double>(total_contours)));
        }
    }

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    if (!combined.empty()) {
        core::SceneObject obj;
        obj.name = "trace_monochrome";
        obj.style.fill = options.foreground_color;
        obj.style.stroke = core::NoPaint{};
        obj.style.fill_rule = core::FillRule::EvenOdd;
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

    detail::QuantizedImage quant;
    {
        StageTimer timer(stage_ms, "quantize");
        auto quant_res = detail::quantize_colors(denoised, image.width(), image.height(),
                                                 options.max_colors, options.auto_colors, cancel_flag);
        if (!quant_res) {
            return core::Unexpected(quant_res.error());
        }
        quant = std::move(*quant_res);
    }
    report_progress(progress, 0.35);

    const auto& palette = quant.palette;
    const auto& labels = quant.labels;
    const auto& counts = quant.counts;

    std::vector<std::size_t> order(palette.size());
    for (std::size_t i = 0; i < palette.size(); ++i) {
        order[i] = i;
    }
    auto pack_rgb = [](core::Color c) noexcept -> std::uint32_t {
        return (static_cast<std::uint32_t>(c.r) << 16U) |
               (static_cast<std::uint32_t>(c.g) << 8U) | static_cast<std::uint32_t>(c.b);
    };
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (options.stack_gapless && counts[a] != counts[b]) {
            return counts[a] > counts[b];
        }
        return pack_rgb(palette[a]) < pack_rgb(palette[b]);
    });

    TraceResult result;
    const double w = static_cast<double>(image.width());
    const double h = static_cast<double>(image.height());
    result.document.set_dimensions(w, h, {0.0, 0.0, w, h});

    geom::BezierFitOptions fit_opts;
    fit_opts.max_error = options.bezier_max_error;
    fit_opts.corner_angle_deg = options.corner_angle_deg;

    std::size_t total_nodes = 0;
    std::size_t total_speckles = 0;
    std::vector<std::uint8_t> mask(labels.size(), 0);
    StageTimer geometry_timer(stage_ms, "geometry");

    for (std::size_t idx = 0; idx < order.size(); ++idx) {
        if (is_cancelled(cancel_flag)) {
            return core::Unexpected(core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
        }
        if (total_nodes >= options.max_nodes) {
            break;
        }

        const std::size_t color_idx = order[idx];
        const core::Color col_check = palette[color_idx];
        if (options.ignore_white_bg && col_check.r >= 245 && col_check.g >= 245 &&
            col_check.b >= 245) {
            continue;
        }
        const std::int32_t target_label = static_cast<std::int32_t>(color_idx);
        for (std::size_t p = 0; p < labels.size(); ++p) {
            mask[p] = (labels[p] == target_label) ? 1U : 0U;
        }

        total_speckles += detail::remove_small_speckles(mask, image.width(), image.height(),
                                                        options.min_speckle_area);

        auto contours_res =
            detail::extract_contours(mask, image.width(), image.height(), cancel_flag);
        if (!contours_res) {
            return core::Unexpected(contours_res.error());
        }

        core::PathData layer_path;
        std::optional<geom::DetectedPrimitive> detected_prim;
        if (options.detect_primitives && contours_res->size() == 1) {
            detected_prim = geom::detect_primitive((*contours_res)[0], options.bezier_max_error);
        }

        if (detected_prim.has_value()) {
            const core::Color col = palette[color_idx];
            core::SceneObject grp;
            grp.name = "color_" + col.to_hex();
            grp.geometry = core::GroupGeometry{};
            auto grp_res = result.document.add_object(std::move(grp));
            if (!grp_res) {
                return core::Unexpected(grp_res.error());
            }

            core::SceneObject prim_obj;
            prim_obj.name = "primitive_" + std::to_string(idx);
            prim_obj.style.fill = col;
            prim_obj.style.stroke = core::NoPaint{};
            if (const auto* r = std::get_if<core::RectGeometry>(&*detected_prim)) {
                prim_obj.geometry = *r;
            } else if (const auto* e = std::get_if<core::EllipseGeometry>(&*detected_prim)) {
                prim_obj.geometry = *e;
            }
            auto add_res = result.document.add_object(std::move(prim_obj), *grp_res);
            if (!add_res) {
                return core::Unexpected(add_res.error());
            }
            total_nodes += 4;
            ++result.stats.path_count;
            ++result.stats.color_count;
        } else {
            for (const auto& poly : *contours_res) {
                if (is_cancelled(cancel_flag)) {
                    return core::Unexpected(
                        core::Error{core::ErrorCode::InvalidState, "Trace cancelled"});
                }
                const auto relaxed = detail::relax_pixel_contour(poly, 2);
                auto simplified = geom::simplify_rdp(relaxed, options.rdp_epsilon, true);
                if (simplified.size() < 3 ||
                    std::abs(geom::signed_polygon_area(simplified)) < 6.0) {
                    continue;
                }
                if (options.detect_primitives) {
                    simplified = geom::snap_near_axis_corners(simplified);
                }
                auto bez_res = geom::fit_bezier(simplified, true, fit_opts);
                if (!bez_res) {
                    return core::Unexpected(bez_res.error());
                }
                const std::size_t seg_nodes = bez_res->node_count();
                if (total_nodes + seg_nodes > options.max_nodes) {
                    break;
                }
                total_nodes += seg_nodes;
                for (const auto& seg : bez_res->segments()) {
                    layer_path.add_segment(seg);
                }
            }

            if (!layer_path.empty()) {
                const core::Color col = palette[color_idx];
                core::SceneObject grp;
                grp.name = "color_" + col.to_hex();
                grp.geometry = core::GroupGeometry{};
                auto grp_res = result.document.add_object(std::move(grp));
                if (!grp_res) {
                    return core::Unexpected(grp_res.error());
                }

                core::SceneObject path_obj;
                path_obj.name = "layer_" + std::to_string(idx);
                path_obj.style.fill = col;
                path_obj.style.stroke = core::NoPaint{};
                path_obj.style.fill_rule = core::FillRule::EvenOdd;
                path_obj.geometry = std::move(layer_path);
                auto add_res = result.document.add_object(std::move(path_obj), *grp_res);
                if (!add_res) {
                    return core::Unexpected(add_res.error());
                }
                ++result.stats.path_count;
                ++result.stats.color_count;
            }
        }

        if (!order.empty()) {
            report_progress(progress,
                            0.35 + 0.60 * (static_cast<double>(idx + 1) /
                                           static_cast<double>(order.size())));
        }
    }

    geometry_timer.stop();
    result.stats.node_count = total_nodes;
    result.stats.speckles_removed = total_speckles;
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

}  // namespace

TraceOptions TraceOptions::from_preset(TracePreset preset) noexcept {
    TraceOptions opts;
    opts.preset = preset;
    switch (preset) {
        case TracePreset::Logo:
            opts.min_speckle_area = 6;
            opts.rdp_epsilon = 0.75;
            opts.bezier_max_error = 1.2;
            opts.corner_angle_deg = 55.0;
            break;
        case TracePreset::Icon:
            opts.min_speckle_area = 4;
            opts.rdp_epsilon = 0.5;
            opts.bezier_max_error = 0.8;
            opts.corner_angle_deg = 50.0;
            break;
        case TracePreset::Sprite:
            opts.mode = TraceMode::PixelArt;
            opts.min_speckle_area = 0;
            opts.rdp_epsilon = 0.0;
            opts.bezier_max_error = 0.0;
            break;
        case TracePreset::Sketch:
            opts.min_speckle_area = 8;
            opts.rdp_epsilon = 1.0;
            opts.bezier_max_error = 1.8;
            opts.corner_angle_deg = 65.0;
            break;
        case TracePreset::Custom:
            break;
    }
    return opts;
}

core::Expected<TraceResult> trace_image(const ImageBuffer& image, const TraceOptions& options,
                                        const std::atomic<bool>* cancel_flag,
                                        const ProgressCallback& progress) {
    if (image.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Input image is empty"});
    }
    const auto start_time = std::chrono::steady_clock::now();

    switch (options.mode) {
        case TraceMode::Monochrome:
            return trace_monochrome(image, options, cancel_flag, progress, start_time);
        case TraceMode::Color:
            return trace_color(image, options, cancel_flag, progress, start_time);
        case TraceMode::PixelArt:
            return trace_pixel_art(image, options, cancel_flag, progress, start_time);
        case TraceMode::Centerline:
            return trace_centerline(image, options, cancel_flag, progress, start_time);
    }
    return core::Unexpected(core::Error{core::ErrorCode::InvalidArgument, "Unknown trace mode"});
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
