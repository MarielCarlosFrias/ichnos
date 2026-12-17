#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>

#include "ichnos/core/document.hpp"
#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"
#include "ichnos/trace/image.hpp"
#include "ichnos/trace/quality.hpp"

namespace ichnos::trace {

enum class TraceMode : std::uint8_t {
    Monochrome,
    Color,
    PixelArt,
    Centerline,
};

enum class TracePreset : std::uint8_t {
    Custom,
    Logo,
    Icon,
    Sprite,
    Sketch,
};

struct TraceOptions {
    TraceMode mode{TraceMode::Monochrome};
    TracePreset preset{TracePreset::Logo};

    // Monochrome options
    bool auto_threshold{true};
    std::uint8_t threshold{128};
    bool invert{false};
    std::size_t min_speckle_area{4};

    // Color options
    bool auto_colors{true};
    std::size_t max_colors{8};
    double denoise_strength{0.0};  ///< 0.0 = off, (0.0..1.0] = light edge-preserving denoise.
    bool stack_gapless{true};      ///< Sort color layers largest-first for gapless stacking.
    bool ignore_white_bg{true};    ///< Skip near-white background layers in Color mode (interior
                                    ///< islands of that colour are still re-emitted as bottom layers).
    bool discard_background{true}; ///< Detect and drop the border background (color mode, ADR 0006).
    bool separate_shapes{true};    ///< Emit one object per connected component (mono/color).
    bool fit_page_to_content{false};  ///< Crop the page viewBox to the content bbox + margin.

    bool preserve_strokes{false};         ///< Emit centerline strokes for constant-width bands (D1 item 10).
    double stroke_width_variation{0.05};  ///< Max width CV for stroke preservation (D1 item 10).

    // Perceptual palette options (ADR 0003).
    double merge_delta_e{12.0};    ///< Max Lab distance for merging color clusters.
    double min_color_fraction{0.1}; ///< Minimum pixel share (%) for a cluster to survive.

    // Pixel art / sprite options
    std::uint32_t pixel_scale{0};  ///< 0 = auto-detect upscaled sprite grid; >=1 = explicit scale.
    bool pixel_scale2x{false};     ///< Apply Scale2x (EPX) smoothing before merging rectangles.

    // Curve fitting options
    double rdp_epsilon{0.75};
    double bezier_max_error{1.2};
    double corner_angle_deg{55.0};
    std::size_t max_nodes{100000};
    bool detect_primitives{true};  ///< Replace clean circles/ellipses/rects with primitives.

    core::Color foreground_color{core::Color::black()};
    double stroke_width{2.0};  ///< Stroke width used in Centerline mode.

    /// Returns a copy of options configured for the requested preset.
    [[nodiscard]] static TraceOptions from_preset(TracePreset preset) noexcept;
};

struct TraceStats {
    std::size_t node_count{0};
    std::size_t path_count{0};
    std::size_t color_count{0};
    std::size_t speckles_removed{0};
    double elapsed_ms{0.0};
    std::map<std::string, double> stage_ms;  ///< Per-stage timings ("denoise", "quantize", ...).
    QualityReport quality;                   ///< Filled when the caller evaluates against the source.
};

struct TraceResult {
    core::Document document;
    TraceStats stats;
};

using ProgressCallback = std::function<void(double)>;

/// Vectorizes a raster ImageBuffer into a clean, deterministic core::Document.
/// Supports cooperative cancellation via cancel_flag and progress updates in [0.0, 1.0].
[[nodiscard]] core::Expected<TraceResult> trace_image(
    const ImageBuffer& image, const TraceOptions& options = {},
    const std::atomic<bool>* cancel_flag = nullptr, const ProgressCallback& progress = {});

/// Splits a spritesheet into individual sprite frames (separated by transparent gutters)
/// and vectorizes each frame into its own deterministic core::Document.
[[nodiscard]] core::Expected<std::vector<TraceResult>> trace_spritesheet(
    const ImageBuffer& sheet, const TraceOptions& options = {},
    const std::atomic<bool>* cancel_flag = nullptr, const ProgressCallback& progress = {});

}  // namespace ichnos::trace
