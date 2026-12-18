#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "ichnos/trace/image.hpp"

namespace ichnos::trace {

/// Canonical quality report shared by GUI, CLI and MCP (ADR 0008).
/// All metrics are computed against the reference raster the SVG was traced from.
struct QualityReport {
    std::size_t node_count{0};
    std::size_t path_count{0};
    std::size_t color_count{0};
    std::size_t svg_bytes{0};

    /// False when the two rasters are empty or have different dimensions. In
    /// that case the numeric metrics below are neutral defaults (1.0/0.0), not
    /// measurements; callers must check this flag before trusting them.
    bool dimensions_match{true};

    double iou{1.0};             ///< Intersection-over-union of the foreground masks.
    double ssim{1.0};            ///< SSIM, Gaussian 11x11, sigma 1.5 (canonical definition).
    double max_error_px{0.0};    ///< Symmetric Hausdorff distance between boundaries (px).
    double mean_error_px{0.0};   ///< Mean symmetric boundary distance (px).

    double total_ms{0.0};
    std::map<std::string, double> stage_ms;  ///< Per-stage timings, e.g. "quantize".

    /// Foreground pixels in reference / rendered (diagnostics).
    std::size_t reference_foreground{0};
    std::size_t rendered_foreground{0};
};

/// Compares a rendered candidate against the reference raster and fills the
/// quality metrics. Both images must have identical dimensions.
[[nodiscard]] QualityReport evaluate_quality(const ImageBuffer& reference,
                                             const ImageBuffer& rendered);

/// Canonical SSIM (Gaussian 11x11, sigma 1.5, K1=0.01, K2=0.03) on luma.
[[nodiscard]] double ssim_canonical(const ImageBuffer& reference,
                                    const ImageBuffer& rendered);

}  // namespace ichnos::trace
