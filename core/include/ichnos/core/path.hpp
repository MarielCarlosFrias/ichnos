#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::core {

/// Path segment command types (all coordinates stored in absolute document space).
enum class PathCommand : std::uint8_t {
    MoveTo,
    LineTo,
    QuadTo,
    CubicTo,
    Close,
};

/// Single segment of a vector path.
struct PathSegment {
    PathCommand command{PathCommand::MoveTo};
    Point p1{};  ///< Control point 1 (QuadTo/CubicTo) or endpoint (MoveTo/LineTo).
    Point p2{};  ///< Control point 2 (CubicTo) or endpoint (QuadTo).
    Point p3{};  ///< Endpoint (CubicTo).

    [[nodiscard]] static constexpr PathSegment move_to(Point p) noexcept {
        return {PathCommand::MoveTo, p, {}, {}};
    }

    [[nodiscard]] static constexpr PathSegment line_to(Point p) noexcept {
        return {PathCommand::LineTo, p, {}, {}};
    }

    [[nodiscard]] static constexpr PathSegment quad_to(Point ctrl, Point end) noexcept {
        return {PathCommand::QuadTo, ctrl, end, {}};
    }

    [[nodiscard]] static constexpr PathSegment cubic_to(Point c1, Point c2, Point end) noexcept {
        return {PathCommand::CubicTo, c1, c2, end};
    }

    [[nodiscard]] static constexpr PathSegment close() noexcept {
        return {PathCommand::Close, {}, {}, {}};
    }

    [[nodiscard]] constexpr bool operator==(const PathSegment&) const = default;
};

/// Sequence of path segments forming one or more subpaths.
class PathData {
public:
    PathData() = default;
    explicit PathData(std::vector<PathSegment> segments) : segments_(std::move(segments)) {}

    [[nodiscard]] const std::vector<PathSegment>& segments() const noexcept {
        return segments_;
    }

    void add_segment(const PathSegment& seg) {
        segments_.push_back(seg);
    }

    void move_to(Point p) {
        segments_.push_back(PathSegment::move_to(p));
    }

    void line_to(Point p) {
        segments_.push_back(PathSegment::line_to(p));
    }

    void quad_to(Point ctrl, Point end) {
        segments_.push_back(PathSegment::quad_to(ctrl, end));
    }

    void cubic_to(Point c1, Point c2, Point end) {
        segments_.push_back(PathSegment::cubic_to(c1, c2, end));
    }

    void close() {
        segments_.push_back(PathSegment::close());
    }

    void clear() noexcept {
        segments_.clear();
    }

    [[nodiscard]] bool empty() const noexcept {
        return segments_.empty();
    }

    [[nodiscard]] std::size_t node_count() const noexcept;

    /// Computes conservative axis-aligned bounding box from segment endpoints/control points.
    [[nodiscard]] Rect bounding_box() const noexcept;

    /// Parses an SVG path `d` attribute string (M/m, L/l, H/h, V/v, C/c, S/s, Q/q, T/t, A/a, Z/z).
    [[nodiscard]] static Expected<PathData> from_svg_d(std::string_view d,
                                                       std::size_t max_segments = 250000);

    /// Serializes path segments to a compact SVG `d` attribute string.
    [[nodiscard]] std::string to_svg_d(int precision = 3) const;

    [[nodiscard]] bool operator==(const PathData&) const = default;

private:
    std::vector<PathSegment> segments_;
};

}  // namespace ichnos::core
