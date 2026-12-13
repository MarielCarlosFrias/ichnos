#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "ichnos/core/error.hpp"

namespace ichnos::core {

/// Strong identifier for any object in a Document. Zero represents an invalid/null ID.
struct ObjectId {
    std::uint64_t value{0};

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return value != 0;
    }

    [[nodiscard]] constexpr auto operator<=>(const ObjectId&) const = default;
};

/// 2D point in document coordinates (pixels / user units).
struct Point {
    double x{0.0};
    double y{0.0};

    [[nodiscard]] constexpr bool operator==(const Point&) const = default;
};

/// Axis-aligned bounding box in document coordinates.
struct Rect {
    double x{0.0};
    double y{0.0};
    double width{0.0};
    double height{0.0};

    [[nodiscard]] constexpr bool is_empty() const noexcept {
        return width <= 0.0 || height <= 0.0;
    }

    [[nodiscard]] constexpr double right() const noexcept {
        return x + width;
    }

    [[nodiscard]] constexpr double bottom() const noexcept {
        return y + height;
    }

    [[nodiscard]] constexpr bool operator==(const Rect&) const = default;

    /// Returns the smallest Rect enclosing both *this and other.
    [[nodiscard]] Rect united(const Rect& other) const noexcept;
};

/// 2D affine transformation matrix [a c e; b d f; 0 0 1] following SVG matrix(a,b,c,d,e,f).
struct Transform {
    double a{1.0};
    double b{0.0};
    double c{0.0};
    double d{1.0};
    double e{0.0};
    double f{0.0};

    [[nodiscard]] static constexpr Transform identity() noexcept {
        return {};
    }

    [[nodiscard]] static constexpr Transform translation(double tx, double ty) noexcept {
        return {1.0, 0.0, 0.0, 1.0, tx, ty};
    }

    [[nodiscard]] static constexpr Transform scaling(double sx, double sy) noexcept {
        return {sx, 0.0, 0.0, sy, 0.0, 0.0};
    }

    [[nodiscard]] static Transform rotation(double degrees) noexcept;
    [[nodiscard]] static Transform rotation_around(double degrees, double cx, double cy) noexcept;

    [[nodiscard]] constexpr bool is_identity() const noexcept {
        return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0 && e == 0.0 && f == 0.0;
    }

    [[nodiscard]] Point apply(Point p) const noexcept;
    [[nodiscard]] Rect apply_bounds(const Rect& r) const noexcept;
    [[nodiscard]] Transform multiplied(const Transform& rhs) const noexcept;
    [[nodiscard]] Transform inverted() const noexcept;

    [[nodiscard]] constexpr bool operator==(const Transform&) const = default;
};

/// 8-bit per channel RGBA color.
struct Color {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    std::uint8_t a{255};

    [[nodiscard]] static constexpr Color black() noexcept {
        return {0, 0, 0, 255};
    }

    [[nodiscard]] static constexpr Color white() noexcept {
        return {255, 255, 255, 255};
    }

    [[nodiscard]] static constexpr Color transparent() noexcept {
        return {0, 0, 0, 0};
    }

    /// Parses "#RGB", "#RRGGBB", "#RRGGBBAA", "rgb(r,g,b)", or common named SVG colors.
    [[nodiscard]] static Expected<Color> parse(std::string_view text);

    /// Formats as "#rrggbb" (or "#rrggbbaa" if alpha < 255).
    [[nodiscard]] std::string to_hex() const;

    [[nodiscard]] constexpr bool operator==(const Color&) const = default;
};

}  // namespace ichnos::core
