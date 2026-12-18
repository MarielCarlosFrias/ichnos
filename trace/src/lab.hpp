#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "ichnos/core/types.hpp"

namespace ichnos::trace::detail {

// CIELAB conversion and perceptual color clustering helpers (ADR 0003).

struct Lab {
    double L{0.0};
    double a{0.0};
    double b{0.0};
};

[[nodiscard]] Lab rgb_to_lab(core::Color rgb) noexcept;
[[nodiscard]] core::Color lab_to_rgb(Lab lab) noexcept;
[[nodiscard]] double delta_e(Lab x, Lab y) noexcept;

/// Shadow-aware perceptual distance for merging identical-looking colours
/// (e.g. #0b0b0b vs #1f1f1f): the Lab L difference is discounted in deep
/// shadows while the chromatic difference stays strict.
[[nodiscard]] double phantom_delta_e(Lab x, Lab y) noexcept;

struct ColorCluster {
    Lab lab{};
    core::Color rgb{};   ///< Representative output color.
    std::uint64_t pixels{0};
};

/// Perceptual palette quantization (ADR 0003):
///  1. exact-color histogram (bounded),
///  2. median-cut seeding in Lab (split at the largest channel gap, not at the
///     median pixel count),
///  3. agglomerative merging of nearest clusters while delta-E stays under the
///     threshold and the cluster count exceeds the budget,
///  4. clusters below a minimum pixel fraction are dropped (their pixels are
///     re-assigned to the nearest survivor).
/// Anti-aliasing pixels therefore never become their own colors.
[[nodiscard]] std::vector<ColorCluster> quantize_lab(const core::Color* pixels,
                                                    std::size_t count,
                                                    std::size_t max_colors,
                                                    double merge_delta_e,
                                                    double min_fraction,
                                                    const std::atomic<bool>* cancel_flag);

/// Same quantizer fed by a tightly packed RGBA8 buffer (no intermediate
/// core::Color copy needed when the source is already an image byte buffer).
[[nodiscard]] std::vector<ColorCluster> quantize_lab_rgba(const std::uint8_t* rgba,
                                                          std::size_t count,
                                                          std::size_t max_colors,
                                                          double merge_delta_e,
                                                          double min_fraction,
                                                          const std::atomic<bool>* cancel_flag);

}  // namespace ichnos::trace::detail
