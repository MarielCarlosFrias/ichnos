#pragma once

#include <cstddef>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/path.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::geom {

/// Squared Euclidean distance between two 2D points.
[[nodiscard]] double distance_sq(core::Point a, core::Point b) noexcept;

/// Euclidean distance between two 2D points.
[[nodiscard]] double distance(core::Point a, core::Point b) noexcept;

/// Signed area of a closed polygon (positive = CCW in Y-down? Wait: standard shoelace).
[[nodiscard]] double signed_polygon_area(const std::vector<core::Point>& pts) noexcept;


/// Simplifies an open or closed polyline using the Ramer-Douglas-Peucker algorithm.
[[nodiscard]] std::vector<core::Point> simplify_rdp(const std::vector<core::Point>& points,
                                                    double epsilon, bool closed = false);

/// Options controlling Schneider's cubic Bézier curve fitting.
struct BezierFitOptions {
    double max_error{1.5};        ///< Maximum allowed squared/euclidean distance error (px).
    double corner_angle_deg{55.0}; ///< Angle threshold (degrees) below which a vertex is a corner.
    std::size_t max_iterations{4}; ///< Newton-Raphson reparameterization iterations.
};

/// Fits smooth cubic Bézier segments (with corner preservation) to a polyline.
/// Returns a PathData starting with MoveTo (and ending with Close if closed == true).
[[nodiscard]] core::Expected<core::PathData> fit_bezier(const std::vector<core::Point>& points,
                                                        bool closed,
                                                        const BezierFitOptions& options = {});

}  // namespace ichnos::geom
