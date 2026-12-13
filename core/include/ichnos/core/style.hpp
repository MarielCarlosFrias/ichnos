#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "ichnos/core/types.hpp"

namespace ichnos::core {

/// Single color stop in a linear or radial gradient.
struct GradientStop {
    double offset{0.0};  ///< Normalized stop position in [0.0, 1.0].
    Color color{Color::black()};
    double opacity{1.0};

    [[nodiscard]] bool operator==(const GradientStop&) const = default;
};

/// Linear gradient definition in objectBoundingBox or userSpaceOnUse coordinates.
struct LinearGradient {
    std::string id;
    double x1{0.0};
    double y1{0.0};
    double x2{1.0};
    double y2{0.0};
    bool user_space_on_use{false};
    std::vector<GradientStop> stops;

    [[nodiscard]] bool operator==(const LinearGradient&) const = default;
};

/// Radial gradient definition in objectBoundingBox or userSpaceOnUse coordinates.
struct RadialGradient {
    std::string id;
    double cx{0.5};
    double cy{0.5};
    double r{0.5};
    double fx{0.5};
    double fy{0.5};
    bool user_space_on_use{false};
    std::vector<GradientStop> stops;

    [[nodiscard]] bool operator==(const RadialGradient&) const = default;
};

/// Paint value representing no paint, a solid color, or a reference to a gradient ID.
struct NoPaint {
    [[nodiscard]] bool operator==(const NoPaint&) const = default;
};

struct GradientRef {
    std::string gradient_id;

    [[nodiscard]] bool operator==(const GradientRef&) const = default;
};

using Paint = std::variant<NoPaint, Color, GradientRef>;

enum class LineCap : std::uint8_t { Butt, Round, Square };
enum class LineJoin : std::uint8_t { Miter, Round, Bevel };
enum class FillRule : std::uint8_t { NonZero, EvenOdd };

/// Visual presentation attributes of a SceneObject.
struct Style {
    Paint fill{Color::black()};
    Paint stroke{NoPaint{}};
    double stroke_width{1.0};
    double opacity{1.0};
    double fill_opacity{1.0};
    double stroke_opacity{1.0};
    LineCap stroke_linecap{LineCap::Butt};
    LineJoin stroke_linejoin{LineJoin::Miter};
    double stroke_miterlimit{4.0};
    FillRule fill_rule{FillRule::NonZero};
    bool shape_rendering_crisp{false};  ///< Emits shape-rendering="crispEdges" for pixel art.

    [[nodiscard]] bool operator==(const Style&) const = default;
};

}  // namespace ichnos::core
