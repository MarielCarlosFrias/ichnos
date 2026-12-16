#pragma once

#include <vector>

#include "ichnos/core/types.hpp"

namespace ichnos::trace {

/// One connected region of a traced mask: its outer loop first, hole loops
/// after, plus the bounding box of everything in it.
struct LoopComponent {
    std::vector<std::vector<core::Point>> loops;  ///< Outer loop first, holes after.
    core::Rect bounds{};                          ///< Union bbox of all loops.
};

/// Groups marching-squares loops into connected components by containment:
/// a loop contained in another belongs to it (innermost container wins);
/// uncontained loops are component roots. Roots keep input order.
[[nodiscard]] std::vector<LoopComponent> split_loops_into_components(
    const std::vector<std::vector<core::Point>>& loops);

/// Stroke width of a hollow component: ring area over outer perimeter.
/// Components without holes are filled shapes and report infinity (never
/// "thin"). Reserved for the deferred per-boundary Color tolerance work;
/// monochrome adaptive tolerance was ruled out by CLI evidence (tighter
/// tolerances cost 2x nodes for no Hausdorff-max gain).
[[nodiscard]] double estimated_stroke_thickness(const LoopComponent& comp);

/// Orders components for reading: rows top-to-bottom (band = 0.6 * median
/// component height), within a row left-to-right.
[[nodiscard]] std::vector<LoopComponent> sort_reading_order(
    std::vector<LoopComponent> comps);

}  // namespace ichnos::trace