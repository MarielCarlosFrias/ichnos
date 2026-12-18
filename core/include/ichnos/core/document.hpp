#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "ichnos/core/error.hpp"
#include "ichnos/core/object.hpp"
#include "ichnos/core/style.hpp"
#include "ichnos/core/types.hpp"

namespace ichnos::core {

struct ViewBox {
    double min_x{0.0};
    double min_y{0.0};
    double width{512.0};
    double height{512.0};

    [[nodiscard]] bool operator==(const ViewBox&) const = default;
};

using GradientVariant = std::variant<LinearGradient, RadialGradient>;

/// Owns all SceneObjects, gradients, and document metadata.
/// Uses flat storage keyed by stable ObjectId so references never dangle.
class Document {
public:
    Document();

    [[nodiscard]] double width() const noexcept {
        return width_;
    }

    [[nodiscard]] double height() const noexcept {
        return height_;
    }

    [[nodiscard]] const ViewBox& view_box() const noexcept {
        return view_box_;
    }

    void set_dimensions(double width, double height, ViewBox vb);

    [[nodiscard]] ObjectId root_id() const noexcept {
        return root_id_;
    }

    /// Allocates a fresh ID, or an invalid ID when the ID space is exhausted.
    [[nodiscard]] ObjectId allocate_id() noexcept;

    /// Ensures future allocate_id() calls never collide with imported IDs.
    void ensure_min_next_id(std::uint64_t min_id) noexcept;

    /// Adds a new object under parent_id (defaults to root_id() if invalid).
    /// Assigns a fresh ObjectId if obj.id is invalid.
    [[nodiscard]] Expected<ObjectId> add_object(SceneObject obj, ObjectId parent_id = {});

    /// Inserts an object with an already-assigned valid ObjectId at an optional child index.
    [[nodiscard]] Expected<void> insert_object_at(SceneObject obj, ObjectId parent_id,
                                                  std::optional<std::size_t> index = std::nullopt);

    /// Removes an object (and recursively its subtree) and returns the removed objects
    /// (subtree root first) along with its former parent and index, enabling exact undo.
    struct RemovedSubtree {
        ObjectId parent_id;
        std::size_t index_in_parent{0};
        std::vector<SceneObject> objects;  ///< Pre-order list of removed objects.
    };

    [[nodiscard]] Expected<RemovedSubtree> remove_object(ObjectId id);

    /// Moves an object to the front (top) or back (bottom) of its parent group's paint order.
    [[nodiscard]] Expected<void> reorder_object(ObjectId id, bool to_front);

    [[nodiscard]] const SceneObject* find_object(ObjectId id) const noexcept;
    [[nodiscard]] SceneObject* find_object_mut(ObjectId id) noexcept;

    [[nodiscard]] std::size_t object_count() const noexcept {
        return objects_.size();
    }

    [[nodiscard]] std::size_t total_path_nodes() const noexcept;

    /// Computes transformed bounding box in document coordinates (recursive for groups).
    [[nodiscard]] Rect object_bounds(ObjectId id) const noexcept;

    /// Gradient registry. Insertion order is preserved for deterministic serialization.
    void set_gradient(GradientVariant gradient);
    [[nodiscard]] const GradientVariant* find_gradient(std::string_view id) const noexcept;
    /// Node-stable container: references remain valid across insertions, so find_gradient()
    /// pointers survive later set_gradient() calls (deque never invalidates references).
    [[nodiscard]] const std::deque<GradientVariant>& gradients() const noexcept {
        return gradients_;
    }

private:
    static constexpr std::size_t kMaxTraversalDepth = 512;

    double width_{512.0};
    double height_{512.0};
    ViewBox view_box_{0.0, 0.0, 512.0, 512.0};
    ObjectId root_id_{1};
    std::uint64_t next_id_{2};
    std::unordered_map<std::uint64_t, SceneObject> objects_;
    std::deque<GradientVariant> gradients_;
    std::unordered_map<std::string, std::size_t> gradient_index_;

    void collect_subtree(ObjectId id, std::vector<SceneObject>& out) const;
    [[nodiscard]] Rect object_bounds_impl(ObjectId id, std::size_t depth) const noexcept;
};

}  // namespace ichnos::core
