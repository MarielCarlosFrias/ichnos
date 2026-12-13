#pragma once

#include <optional>
#include <variant>
#include <vector>

#include "ichnos/core/object.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::geom {

using DetectedPrimitive = std::variant<core::RectGeometry, core::EllipseGeometry>;

/// Attempts to fit an axis-aligned rectangle or ellipse/circle to a closed contour.
/// Returns std::nullopt if the contour is not well-approximated within max_error.
[[nodiscard]] std::optional<DetectedPrimitive> detect_primitive(
    const std::vector<core::Point>& closed_poly, double max_error = 1.5) noexcept;

/// Snaps nearly-horizontal or nearly-vertical edges in a polygon to exact axis alignment.
[[nodiscard]] std::vector<core::Point> snap_near_axis_corners(
    const std::vector<core::Point>& points, double max_angle_deg = 3.0);

}  // namespace ichnos::geom
