#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "ichnos/core/path.hpp"
#include "ichnos/core/style.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::core {

enum class ObjectKind : std::uint8_t {
    Group,
    Rect,
    Ellipse,
    Path,
};

struct GroupGeometry {
    std::vector<ObjectId> children;

    [[nodiscard]] bool operator==(const GroupGeometry&) const = default;
};

struct RectGeometry {
    double x{0.0};
    double y{0.0};
    double width{0.0};
    double height{0.0};
    double rx{0.0};
    double ry{0.0};

    [[nodiscard]] bool operator==(const RectGeometry&) const = default;
};

struct EllipseGeometry {
    double cx{0.0};
    double cy{0.0};
    double rx{0.0};
    double ry{0.0};

    [[nodiscard]] bool operator==(const EllipseGeometry&) const = default;
};

using GeometryVariant = std::variant<GroupGeometry, RectGeometry, EllipseGeometry, PathData>;

/// Represents a single node in the document scene tree.
struct SceneObject {
    ObjectId id{};
    ObjectId parent_id{};
    std::string name;
    bool visible{true};
    bool locked{false};
    Transform transform{Transform::identity()};
    Style style{};
    GeometryVariant geometry{GroupGeometry{}};

    [[nodiscard]] ObjectKind kind() const noexcept {
        return static_cast<ObjectKind>(geometry.index());
    }

    [[nodiscard]] bool is_group() const noexcept {
        return std::holds_alternative<GroupGeometry>(geometry);
    }

    /// Local bounding box (excluding children for groups; use Document::object_bounds for full).
    [[nodiscard]] Rect local_bounds() const noexcept {
        if (const auto* r = std::get_if<RectGeometry>(&geometry)) {
            return {r->x, r->y, r->width, r->height};
        }
        if (const auto* e = std::get_if<EllipseGeometry>(&geometry)) {
            return {e->cx - e->rx, e->cy - e->ry, e->rx * 2.0, e->ry * 2.0};
        }
        if (const auto* p = std::get_if<PathData>(&geometry)) {
            return p->bounding_box();
        }
        return {};
    }

    [[nodiscard]] bool operator==(const SceneObject&) const = default;
};

}  // namespace ichnos::core
