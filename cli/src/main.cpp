#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "ichnos/core/document.hpp"
#include "ichnos/core/numeric.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/analyze.hpp"
#include "ichnos/trace/quality.hpp"
#include "ichnos/trace/trace.hpp"

namespace {

#ifndef ICHNOS_CLI_VERSION
#define ICHNOS_CLI_VERSION "0.0.0"
#endif
constexpr std::string_view kVersion = ICHNOS_CLI_VERSION;

void print_help() {
    std::cout <<
        "ichnos-cli " << kVersion << " - Offline SVG editor & vectorizer\n\n"
        "Usage:\n"
        "  ichnos-cli trace <input_image> -o <output.svg> [options]\n"
        "  ichnos-cli batch <input_dir> -o <output_dir> [options]\n"
        "  ichnos-cli validate <input.svg> [--json]\n"
        "  ichnos-cli render <input.svg> -o <output.png> [--width W] [--height H]\n"
        "  ichnos-cli --version | --help\n\n"
        "Trace options:\n"
        "  --mode mono|color|sprite   Vectorization mode (default: mono)\n"
        "  --preset logo|icon|sprite|sketch\n"
        "  --colors N                 Target color count (disables auto-colors)\n"
        "  --auto-colors              Automatically detect color count\n"
        "  --threshold N              Manual luminance threshold 0..255\n"
        "  --invert                   Invert monochrome mask\n"
        "  --denoise F                Light denoise strength 0.0..1.0\n"
        "  --rdp F                    RDP simplification epsilon (px)\n"
        "  --bezier-error F           Max Bezier fit error (px)\n"
        "  --separate-shapes          Split traced shapes into separate objects (default)\n"
        "  --no-separate-shapes       Emit one compound path per color instead\n"
        "  --fit-page                 Crop the page viewBox to the traced content\n"
        "  --max-nodes N              Maximum output nodes\n"
        "  --scale N                  Explicit pixel-art block scale\n"
        "  --scale2x                  Apply Scale2x smoothing in sprite mode\n"
        "  --spritesheet              Split spritesheet into one SVG per frame\n"
        "  --metrics                  Compute SSIM and print quality metrics\n"
        "  --report                   Print the full quality report (nodes, error, IoU, SSIM, time)\n"
        "  --ignore-white-bg          Discard the near-white background layer (color mode)\n"
        "  --keep-background          Keep the near-white background layer (color mode)\n"
        "  --preserve-strokes         Emit centerline strokes for constant-width bands (mono)\n"
        "  --corner-angle F           Corner angle threshold in degrees (default: 55)\n"
        "  --merge-delta-e F          Lab distance for merging color clusters\n"
        "  --min-color-fraction F     Minimum pixel share (%) for a color cluster to survive\n"
        "  --pixel-scale N            Explicit pixel-art block scale (alias: --scale)\n"
        "  --stroke-width F           Stroke width used in centerline/sketch mode\n"
        "  --detect-primitives        Replace clean circles/ellipses/rects with primitives\n"
        "  --no-detect-primitives     Disable primitive detection\n"
        "  --auto                     Analyse the image type and choose mode/preset automatically\n"
        "  --json                     Emit machine-readable JSON output\n";
}

[[nodiscard]] std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char ch : s) {
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out.push_back(ch);
                break;
        }
    }
    return out;
}

template <typename T>
[[nodiscard]] bool parse_num(std::string_view sv, T& out) {
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

// libc++ (macOS) has no floating-point std::from_chars; the portable helper
// keeps CLI number parsing identical on every platform.
[[nodiscard]] bool parse_num(std::string_view sv, double& out) {
    return ichnos::core::parse_double(sv, out);
}

// Emit a double as a JSON number. nan/inf are not valid JSON literals, so they
// become null (a degenerate quality metric is "no measurement", not a number).
[[nodiscard]] std::string json_num(double v) {
    if (!std::isfinite(v)) {
        return "null";
    }
    std::ostringstream oss;
    oss << v;
    return oss.str();
}

// Explicit overrides collected while parsing; composed after parsing so that
// the order of the flags never changes the result (ADR 0009).
struct CliTraceConfig {
    std::optional<ichnos::trace::TracePreset> preset;
    std::optional<ichnos::trace::TraceMode> mode;
    std::optional<bool> auto_colors;
    std::optional<std::size_t> max_colors;
    std::optional<std::uint8_t> threshold;
    std::optional<bool> auto_threshold;
    std::optional<bool> invert;
    std::optional<double> denoise_strength;
    std::optional<double> rdp_epsilon;
    std::optional<double> bezier_max_error;
    std::optional<std::size_t> max_nodes;
    std::optional<std::uint32_t> pixel_scale;
    std::optional<bool> pixel_scale2x;
    std::optional<bool> ignore_white_bg;
    std::optional<bool> preserve_strokes;
    std::optional<bool> fit_page;
    std::optional<bool> separate_shapes;
    std::optional<double> corner_angle_deg;
    std::optional<double> merge_delta_e;
    std::optional<double> min_color_fraction;
    std::optional<double> stroke_width;
    std::optional<bool> detect_primitives;
    bool auto_analyze{false};
    std::optional<ichnos::trace::TraceOptions> from_analysis_;
    std::filesystem::path input;
    std::filesystem::path output;
    bool spritesheet{false};
    bool metrics{false};
    bool report{false};
    bool json{false};
    std::uint32_t render_width{0};
    std::uint32_t render_height{0};

    // Applies the collected overrides on top of the requested preset.
    [[nodiscard]] ichnos::trace::TraceOptions trace_options() const {
        ichnos::trace::TraceOptions opts = from_analysis_
            ? *from_analysis_
            : ichnos::trace::TraceOptions::from_preset(preset.value_or(ichnos::trace::TracePreset::Logo));
        if (mode) opts.mode = *mode;
        if (auto_colors) opts.auto_colors = *auto_colors;
        if (max_colors) {
            opts.auto_colors = false;
            opts.max_colors = *max_colors;
        }
        if (auto_threshold) opts.auto_threshold = *auto_threshold;
        if (threshold) {
            opts.auto_threshold = false;
            opts.threshold = *threshold;
        }
        if (invert) opts.invert = *invert;
        if (denoise_strength) opts.denoise_strength = *denoise_strength;
        if (rdp_epsilon) opts.rdp_epsilon = *rdp_epsilon;
        if (bezier_max_error) opts.bezier_max_error = *bezier_max_error;
        if (max_nodes) opts.max_nodes = *max_nodes;
        if (pixel_scale) opts.pixel_scale = *pixel_scale;
        if (pixel_scale2x) opts.pixel_scale2x = *pixel_scale2x;
        if (ignore_white_bg) opts.ignore_white_bg = *ignore_white_bg;
        if (preserve_strokes) opts.preserve_strokes = *preserve_strokes;
        if (fit_page) opts.fit_page_to_content = *fit_page;
        if (separate_shapes) opts.separate_shapes = *separate_shapes;
        if (corner_angle_deg) opts.corner_angle_deg = *corner_angle_deg;
        if (merge_delta_e) opts.merge_delta_e = *merge_delta_e;
        if (min_color_fraction) opts.min_color_fraction = *min_color_fraction;
        if (stroke_width) opts.stroke_width = *stroke_width;
        if (detect_primitives) opts.detect_primitives = *detect_primitives;
        return opts;
    }
};

[[nodiscard]] bool parse_trace_flags(const std::vector<std::string_view>& args,
                                     std::size_t start_idx, CliTraceConfig& cfg,
                                     std::string& err) {
    for (std::size_t i = start_idx; i < args.size(); ++i) {
        const std::string_view a = args[i];
        auto need_val = [&](std::string_view flag) -> std::string_view {
            if (i + 1 >= args.size()) {
                err = "Missing value for " + std::string(flag);
                return {};
            }
            return args[++i];
        };

        if (a == "-o" || a == "--output") {
            const auto v = need_val(a);
            if (!err.empty()) {
                return false;
            }
            cfg.output = std::filesystem::path(v);
        } else if (a == "--mode") {
            const auto v = need_val(a);
            if (!err.empty()) {
                return false;
            }
            if (v == "mono") {
                cfg.mode = ichnos::trace::TraceMode::Monochrome;
            } else if (v == "color") {
                cfg.mode = ichnos::trace::TraceMode::Color;
            } else if (v == "sprite") {
                cfg.mode = ichnos::trace::TraceMode::PixelArt;
            } else if (v == "centerline") {
                cfg.mode = ichnos::trace::TraceMode::Centerline;
            } else {
                err = "Unknown mode: " + std::string(v);
                return false;
            }
        } else if (a == "--preset") {
            const auto v = need_val(a);
            if (!err.empty()) {
                return false;
            }
            if (v == "logo") {
                cfg.preset = ichnos::trace::TracePreset::Logo;
            } else if (v == "icon") {
                cfg.preset = ichnos::trace::TracePreset::Icon;
            } else if (v == "sprite") {
                cfg.preset = ichnos::trace::TracePreset::Sprite;
            } else if (v == "sketch") {
                cfg.preset = ichnos::trace::TracePreset::Sketch;
            } else {
                err = "Unknown preset: " + std::string(v);
                return false;
            }
        } else if (a == "--colors") {
            const auto v = need_val(a);
            std::size_t n = 0;
            if (!err.empty() || !parse_num(v, n) || n < 2 || n > 64) {
                err = "Invalid --colors value (expected 2..64)";
                return false;
            }
            cfg.max_colors = n;
        } else if (a == "--auto-colors") {
            cfg.auto_colors = true;
        } else if (a == "--threshold") {
            const auto v = need_val(a);
            std::uint32_t t = 0;
            if (!err.empty() || !parse_num(v, t) || t > 255) {
                err = "Invalid --threshold value (expected 0..255)";
                return false;
            }
            cfg.threshold = static_cast<std::uint8_t>(t);
        } else if (a == "--auto-threshold") {
            cfg.auto_threshold = true;
        } else if (a == "--invert") {
            cfg.invert = true;
        } else if (a == "--denoise") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --denoise value";
                return false;
            }
            cfg.denoise_strength = d;
        } else if (a == "--rdp") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --rdp value";
                return false;
            }
            cfg.rdp_epsilon = d;
        } else if (a == "--bezier-error") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --bezier-error value";
                return false;
            }
            cfg.bezier_max_error = d;
        } else if (a == "--max-nodes") {
            const auto v = need_val(a);
            std::size_t n = 0;
            if (!err.empty() || !parse_num(v, n)) {
                err = "Invalid --max-nodes value";
                return false;
            }
            cfg.max_nodes = n;
        } else if (a == "--corner-angle") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --corner-angle value";
                return false;
            }
            cfg.corner_angle_deg = d;
        } else if (a == "--merge-delta-e") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --merge-delta-e value";
                return false;
            }
            cfg.merge_delta_e = d;
        } else if (a == "--min-color-fraction") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --min-color-fraction value";
                return false;
            }
            cfg.min_color_fraction = d;
        } else if (a == "--stroke-width") {
            const auto v = need_val(a);
            double d = 0.0;
            if (!err.empty() || !parse_num(v, d)) {
                err = "Invalid --stroke-width value";
                return false;
            }
            cfg.stroke_width = d;
        } else if (a == "--detect-primitives") {
            cfg.detect_primitives = true;
        } else if (a == "--no-detect-primitives") {
            cfg.detect_primitives = false;
        } else if (a == "--scale" || a == "--pixel-scale") {
            const auto v = need_val(a);
            std::uint32_t n = 0;
            if (!err.empty() || !parse_num(v, n)) {
                err = "Invalid --scale value";
                return false;
            }
            cfg.pixel_scale = n;
        } else if (a == "--scale2x") {
            cfg.pixel_scale2x = true;
        } else if (a == "--ignore-white-bg") {
            cfg.ignore_white_bg = true;
        } else if (a == "--keep-background") {
            cfg.ignore_white_bg = false;
        } else if (a == "--auto" || a == "--analyze") {
            cfg.auto_analyze = true;
        } else if (a == "--preserve-strokes") {
            cfg.preserve_strokes = true;
        } else if (a == "--spritesheet") {
            cfg.spritesheet = true;
        } else if (a == "--metrics") {
            cfg.metrics = true;
        } else if (a == "--report") {
            cfg.report = true;
        } else if (a == "--fit-page") {
            cfg.fit_page = true;
        } else if (a == "--separate-shapes") {
            cfg.separate_shapes = true;
        } else if (a == "--no-separate-shapes") {
            cfg.separate_shapes = false;
        } else if (a == "--json") {
            cfg.json = true;
        } else if (a == "--width") {
            const auto v = need_val(a);
            if (!err.empty() || !parse_num(v, cfg.render_width)) {
                err = "Invalid --width value";
                return false;
            }
        } else if (a == "--height") {
            const auto v = need_val(a);
            if (!err.empty() || !parse_num(v, cfg.render_height)) {
                err = "Invalid --height value";
                return false;
            }
        } else if (!a.starts_with("-") && cfg.input.empty()) {
            cfg.input = std::filesystem::path(a);
        } else {
            err = "Unknown argument: " + std::string(a);
            return false;
        }
    }
    return true;
}

// True when two paths denote the same existing file (symlink/relative aware).
[[nodiscard]] bool refers_to_same_file(const std::filesystem::path& a,
                                       const std::filesystem::path& b) {
    std::error_code ec;
    const auto ca = std::filesystem::weakly_canonical(a, ec);
    const auto cb = std::filesystem::weakly_canonical(b, ec);
    if (ec) {
        return !a.empty() && std::filesystem::absolute(a) == std::filesystem::absolute(b);
    }
    return ca == cb;
}

int run_trace(const CliTraceConfig& cfg) {
    if (cfg.input.empty() || cfg.output.empty()) {
        std::cerr << "Error: trace requires <input_image> and -o <output.svg>\n";
        return 1;
    }
    if (refers_to_same_file(cfg.input, cfg.output)) {
        std::cerr << "Error: the output path must differ from the input image "
                     "(it would be overwritten).\n";
        return 1;
    }

    auto img_res = ichnos::render::load_raster_image(cfg.input);
    if (!img_res) {
        std::cerr << "Error: " << img_res.error().message << '\n';
        return 1;
    }

    CliTraceConfig effective = cfg;
    if (cfg.auto_analyze) {
        const auto analysis = ichnos::trace::analyze_image(*img_res);
        effective.from_analysis_ = ichnos::trace::suggested_options(analysis);
        if (!cfg.json) {
            std::cout << "Analysed " << cfg.input.filename().string() << ": type="
                      << ichnos::trace::to_string(analysis.type) << " confidence="
                      << analysis.confidence << " distinct=" << analysis.distinct_colors
                      << " effective=" << analysis.effective_colors << " grid="
                      << analysis.detected_grid << "\n  " << analysis.detail << "\n";
        }
    }

    if (cfg.spritesheet) {
        auto frames_res = ichnos::trace::trace_spritesheet(*img_res, effective.trace_options());
        if (!frames_res) {
            std::cerr << "Error: " << frames_res.error().message << '\n';
            return 1;
        }
        const std::filesystem::path parent = cfg.output.parent_path();
        const std::string stem = cfg.output.stem().string();
        for (std::size_t i = 0; i < frames_res->size(); ++i) {
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "_%03zu.svg", i);
            const std::filesystem::path frame_path = parent / (stem + buf);
            auto save_res = ichnos::svg::save_svg_file((*frames_res)[i].document, frame_path);
            if (!save_res) {
                std::cerr << "Error: " << save_res.error().message << '\n';
                return 1;
            }
        }
        if (cfg.json) {
            std::cout << "{\"ok\":true,\"frames\":" << frames_res->size() << "}\n";
        } else {
            std::cout << "Exported " << frames_res->size() << " sprite frames.\n";
        }
        return 0;
    }

    auto trace_res = ichnos::trace::trace_image(*img_res, effective.trace_options());
    if (!trace_res) {
        std::cerr << "Error: " << trace_res.error().message << '\n';
        return 1;
    }

    auto svg_res = ichnos::svg::write_svg(trace_res->document);
    if (!svg_res) {
        std::cerr << "Error: " << svg_res.error().message << '\n';
        return 1;
    }

    auto write_res = ichnos::svg::write_file_atomic(cfg.output, *svg_res);
    if (!write_res) {
        std::cerr << "Error: " << write_res.error().message << '\n';
        return 1;
    }

    ichnos::trace::QualityReport quality;
    bool have_quality = false;
    // Metrics compare against the source raster at source size; a page crop
    // (fit_page_to_content) breaks the 1:1 alignment, so skip like the GUI
    // preview does on dimension mismatch.
    if ((cfg.metrics || cfg.report) &&
        trace_res->document.width() == static_cast<double>(img_res->width()) &&
        trace_res->document.height() == static_cast<double>(img_res->height())) {
        auto ren_res = ichnos::render::render_document(
            trace_res->document, img_res->width(), img_res->height(),
            ichnos::core::Color::white());
        if (ren_res) {
            quality = ichnos::trace::evaluate_quality(*img_res, *ren_res);
            quality.node_count = trace_res->stats.node_count;
            quality.path_count = trace_res->stats.path_count;
            quality.color_count = trace_res->stats.color_count;
            quality.svg_bytes = svg_res->size();
            quality.total_ms = trace_res->stats.elapsed_ms;
            quality.stage_ms = trace_res->stats.stage_ms;
            have_quality = true;
        }
    }

    if (cfg.json) {
        std::cout << "{\"ok\":true,\"output\":\"" << json_escape(cfg.output.string())
                  << "\",\"nodes\":" << trace_res->stats.node_count
                  << ",\"paths\":" << trace_res->stats.path_count
                  << ",\"colors\":" << trace_res->stats.color_count
                  << ",\"svg_bytes\":" << svg_res->size()
                  << ",\"elapsed_ms\":" << trace_res->stats.elapsed_ms;
        if (have_quality) {
            std::cout << ",\"iou\":" << json_num(quality.iou)
                      << ",\"ssim\":" << json_num(quality.ssim)
                      << ",\"hausdorff_max_px\":" << json_num(quality.max_error_px)
                      << ",\"hausdorff_mean_px\":" << json_num(quality.mean_error_px);
            if (!quality.stage_ms.empty()) {
                std::cout << ",\"stage_ms\":{";
                bool first_stage = true;
                for (const auto& [name, ms] : quality.stage_ms) {
                    if (!first_stage) {
                        std::cout << ",";
                    }
                    first_stage = false;
                    std::cout << "\"" << json_escape(name) << "\":" << json_num(ms);
                }
                std::cout << "}";
            }
        }
        std::cout << "}\n";
    } else if (cfg.report && have_quality) {
        std::cout << "Quality report for " << cfg.input.filename().string() << "\n"
                  << "  nodes            : " << quality.node_count << "\n"
                  << "  paths            : " << quality.path_count << "\n"
                  << "  colors           : " << quality.color_count << "\n"
                  << "  svg bytes        : " << quality.svg_bytes << "\n"
                  << "  IoU              : " << quality.iou << "\n"
                  << "  SSIM (11x11 g1.5): " << quality.ssim << "\n"
                  << "  Hausdorff max/med: " << quality.max_error_px << " / "
                  << quality.mean_error_px << " px\n"
                  << "  total time       : " << quality.total_ms << " ms\n";
        if (!quality.stage_ms.empty()) {
            std::cout << "  stages           :";
            for (const auto& [name, ms] : quality.stage_ms) {
                std::cout << " " << name << "=" << ms << "ms";
            }
            std::cout << "\n";
        }
    } else {
        std::cout << "Traced " << cfg.input.filename().string() << " -> " << cfg.output.string()
                  << " (" << trace_res->stats.node_count << " nodes, "
                  << trace_res->stats.color_count << " colors, " << svg_res->size() << " bytes";
        if (have_quality) {
            std::cout << ", IoU=" << quality.iou << ", SSIM=" << quality.ssim;
        }
        std::cout << ", " << trace_res->stats.elapsed_ms << " ms)\n";
    }
    return 0;
}

[[nodiscard]] bool is_raster_extension(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".webp";
}

int run_batch(const CliTraceConfig& cfg) {
    if (cfg.input.empty() || cfg.output.empty()) {
        std::cerr << "Error: batch requires <input_dir> and -o <output_dir>\n";
        return 1;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(cfg.input, ec)) {
        std::cerr << "Error: input is not a directory: " << cfg.input.string() << '\n';
        return 1;
    }

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(cfg.input, ec)) {
        if (entry.is_regular_file() && is_raster_extension(entry.path())) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::size_t ok_count = 0;
    std::size_t fail_count = 0;
    std::vector<std::string> failed_files;
    std::unordered_set<std::string> used_names;
    for (const auto& file : files) {
        CliTraceConfig item = cfg;
        item.input = file;
        // Unique output name: two inputs sharing a stem (logo.png / logo.jpg)
        // would otherwise silently overwrite each other's SVG.
        std::string unique = file.stem().string() + ".svg";
        for (int suffix = 2; !used_names.insert(unique).second;
             unique = file.stem().string() + "_" + std::to_string(suffix++) + ".svg") {
        }
        item.output = cfg.output / unique;
        if (cfg.auto_analyze) {
            auto img_res = ichnos::render::load_raster_image(file);
            if (img_res) {
                const auto analysis = ichnos::trace::analyze_image(*img_res);
                item.from_analysis_ = ichnos::trace::suggested_options(analysis);
            }
        }
        if (run_trace(item) == 0) {
            ++ok_count;
        } else {
            ++fail_count;
            failed_files.push_back(file.filename().string());
        }
    }

    if (cfg.json) {
        std::cout << "{\"batch_complete\":true,\"succeeded\":" << ok_count
                  << ",\"failed\":" << fail_count << ",\"failed_files\":[";
        for (std::size_t i = 0; i < failed_files.size(); ++i) {
            if (i > 0) {
                std::cout << ",";
            }
            std::cout << "\"" << json_escape(failed_files[i]) << "\"";
        }
        std::cout << "]}\n";
    } else {
        for (const auto& name : failed_files) {
            std::cerr << "Failed: " << name << '\n';
        }
        std::cout << "Batch complete: " << ok_count << " succeeded, " << fail_count << " failed.\n";
    }
    return fail_count == 0 ? 0 : 1;
}

int run_validate(const CliTraceConfig& cfg) {
    if (cfg.input.empty()) {
        std::cerr << "Error: validate requires <input.svg>\n";
        return 1;
    }
    auto res = ichnos::svg::load_svg_file(cfg.input);
    if (!res) {
        if (cfg.json) {
            std::cout << "{\"valid\":false,\"error\":\"" << json_escape(res.error().message)
                      << "\"}\n";
        } else {
            std::cerr << "Invalid SVG: " << res.error().message << '\n';
        }
        return 1;
    }
    if (cfg.json) {
        std::cout << "{\"valid\":true,\"width\":" << json_num(res->document.width())
                  << ",\"height\":" << json_num(res->document.height())
                  << ",\"objects\":" << res->document.object_count()
                  << ",\"nodes\":" << res->document.total_path_nodes()
                  << ",\"warnings\":" << res->warnings.size() << "}\n";
    } else {
        std::cout << "Valid SVG (" << res->document.width() << "x" << res->document.height()
                  << ", " << res->document.object_count() << " objects, "
                  << res->document.total_path_nodes() << " nodes, " << res->warnings.size()
                  << " warnings)\n";
    }
    return 0;
}

int run_render(const CliTraceConfig& cfg) {
    if (cfg.input.empty() || cfg.output.empty()) {
        std::cerr << "Error: render requires <input.svg> and -o <output.png>\n";
        return 1;
    }
    if (refers_to_same_file(cfg.input, cfg.output)) {
        std::cerr << "Error: the output path must differ from the input SVG "
                     "(it would be overwritten).\n";
        return 1;
    }
    auto svg_res = ichnos::svg::load_svg_file(cfg.input);
    if (!svg_res) {
        std::cerr << "Error: " << svg_res.error().message << '\n';
        return 1;
    }
    auto img_res =
        ichnos::render::render_document(svg_res->document, cfg.render_width, cfg.render_height);
    if (!img_res) {
        std::cerr << "Error: " << img_res.error().message << '\n';
        return 1;
    }
    auto save_res = ichnos::render::save_png(*img_res, cfg.output);
    if (!save_res) {
        std::cerr << "Error: " << save_res.error().message << '\n';
        return 1;
    }
    if (cfg.json) {
        std::cout << "{\"ok\":true,\"output\":\"" << json_escape(cfg.output.string())
                  << "\",\"width\":" << img_res->width() << ",\"height\":" << img_res->height()
                  << "}\n";
    } else {
        std::cout << "Rendered " << cfg.output.string() << " (" << img_res->width() << "x"
                  << img_res->height() << ")\n";
    }
    return 0;
}

// Per-command flag gate: validate/render only accept the small flag set that
// applies to them. Trace-only flags were silently accepted (and ignored) by
// those commands, which hid typos like `validate x.svg --mod color`. trace and
// batch use the full trace flag set, so they are not restricted.
[[nodiscard]] std::string irrelevant_flag_error(std::string_view cmd,
                                                const std::vector<std::string_view>& args) {
    std::vector<std::string_view> allowed;
    if (cmd == "validate") {
        allowed = {"--json"};
    } else if (cmd == "render") {
        allowed = {"-o", "--output", "--width", "--height", "--json"};
    } else {
        return {};
    }
    for (std::size_t i = 2; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a.size() > 1 && a.front() == '-' &&
            std::find(allowed.begin(), allowed.end(), a) == allowed.end()) {
            return "Flag '" + std::string(a) + "' does not apply to command '" +
                   std::string(cmd) + "'";
        }
    }
    return {};
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_help();
        return 1;
    }

    std::vector<std::string_view> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    const std::string_view cmd = args[1];
    if (cmd == "--help" || cmd == "-h") {
        print_help();
        return 0;
    }
    if (cmd == "--version" || cmd == "-v") {
        std::cout << "ichnos-cli " << kVersion << '\n';
        return 0;
    }

    if (const std::string flag_err = irrelevant_flag_error(cmd, args); !flag_err.empty()) {
        std::cerr << "Error: " << flag_err << '\n';
        return 1;
    }

    CliTraceConfig cfg;
    std::string err;
    if (!parse_trace_flags(args, 2, cfg, err)) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    if (cmd == "trace") {
        return run_trace(cfg);
    }
    if (cmd == "batch") {
        return run_batch(cfg);
    }
    if (cmd == "validate") {
        return run_validate(cfg);
    }
    if (cmd == "render") {
        return run_render(cfg);
    }

    std::cerr << "Unknown command: " << cmd << '\n';
    print_help();
    return 1;
}
