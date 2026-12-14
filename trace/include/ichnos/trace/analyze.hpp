#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "ichnos/trace/image.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::trace {

/// Image type detected from statistics alone (no AI, no network).
enum class ImageType : std::uint8_t {
    PixelArt,    ///< Flat colors on an exact pixel grid.
    Logo,        ///< Flat colors, sharp edges (logo / icon / illustration).
    LineArt,     ///< Thin dark strokes on a light background.
    Photo,       ///< Many colors, soft edges (photographs, renders).
    Unknown,
};

[[nodiscard]] std::string_view to_string(ImageType type) noexcept;

/// Full analysis result: the detected type plus the suggested pipeline preset.
struct ImageAnalysis {
    ImageType type{ImageType::Unknown};
    float confidence{0.0F};   ///< 0..1 heuristic confidence.
    std::size_t distinct_colors{0};   ///< Exact distinct opaque colors.
    std::size_t effective_colors{0};  ///< After perceptual merging (delta-E).
    double color_entropy{0.0};        ///< Shannon entropy of the color histogram (bits).
    double edge_sharpness{0.0};       ///< Share of edge pixels above a strong gradient.
    double detected_grid{0.0};        ///< Best pixel-grid period (1.0 = no grid).
    std::string detail;               ///< Human-readable explanation.
};

/// Analyses an image and suggests the vectorization type and preset.
[[nodiscard]] ImageAnalysis analyze_image(const ImageBuffer& image);

/// Maps an analysis to concrete pipeline options (preset + mode), ready to pass
/// to trace_image(). Deterministic: same analysis -> same options.
[[nodiscard]] TraceOptions suggested_options(const ImageAnalysis& analysis);

}  // namespace ichnos::trace
