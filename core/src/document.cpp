#include "ichnos/core/document.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <unordered_set>
#include <variant>

namespace ichnos::core {

Document::Document() {
    SceneObject root;
    root.id = root_id_;
    root.name = "Root";
    root.geometry = GroupGeometry{};
    objects_.emplace(root_id_.value, std::move(root));
}

ObjectId Document::allocate_id() noexcept {
    if (next_id_ == 0 || next_id_ == std::numeric_limits<std::uint64_t>::max()) {
        return ObjectId{};
    }
    return ObjectId{next_id_++};
}

void Document::ensure_min_next_id(std::uint64_t min_id) noexcept {
    const std::uint64_t max_id = std::numeric_limits<std::uint64_t>::max();
    if (min_id >= max_id) {
        next_id_ = max_id;
        return;
    }
    if (next_id_ <= min_id) {
        next_id_ = min_id + 1;
    }
}

void Document::set_dimensions(double width, double height, ViewBox vb) {
    width_ = width;
    height_ = height;
    view_box_ = vb;
}

Expected<ObjectId> Document::add_object(SceneObject obj, ObjectId parent_id) {
    if (!obj.id.is_valid()) {
        obj.id = allocate_id();
        if (!obj.id.is_valid()) {
            return Unexpected(Error{ErrorCode::LimitExceeded, "ObjectId space exhausted"});
        }
    } else {
        ensure_min_next_id(obj.id.value);
    }
    const ObjectId target_parent = parent_id.is_valid() ? parent_id : root_id_;
    const ObjectId assigned_id = obj.id;
    auto res = insert_object_at(std::move(obj), target_parent, std::nullopt);
    if (!res) {
        return Unexpected(res.error());
    }
    return assigned_id;
}

Expected<void> Document::insert_object_at(SceneObject obj, ObjectId parent_id,
                                          std::optional<std::size_t> index) {
    if (!obj.id.is_valid()) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "ObjectId must be valid"});
    }
    if (objects_.contains(obj.id.value)) {
        return Unexpected(Error{ErrorCode::AlreadyExists, "Duplicate ObjectId"});
    }
    const SceneObject* parent = find_object(parent_id);
    if (parent == nullptr || !parent->is_group()) {
        return Unexpected(Error{ErrorCode::NotFound, "Parent group not found"});
    }

    obj.parent_id = parent_id;
    const std::uint64_t key = obj.id.value;
    const ObjectId child_id = obj.id;
    const auto [it, inserted] = objects_.emplace(key, std::move(obj));
    if (!inserted) {
        return Unexpected(Error{ErrorCode::AlreadyExists, "Duplicate ObjectId"});
    }

    // emplace() may rehash objects_, invalidating the parent pointer above.
    SceneObject* parent_after = find_object_mut(parent_id);
    if (parent_after == nullptr || !parent_after->is_group()) {
        objects_.erase(it);
        return Unexpected(Error{ErrorCode::NotFound, "Parent group not found"});
    }
    auto& children = std::get<GroupGeometry>(parent_after->geometry).children;
    const std::size_t insert_pos =
        index.has_value() ? std::min(*index, children.size()) : children.size();
    try {
        children.insert(children.begin() + static_cast<std::ptrdiff_t>(insert_pos), child_id);
    } catch (...) {
        objects_.erase(it);
        throw;
    }

    ensure_min_next_id(key);
    return {};
}

void Document::collect_subtree(ObjectId id, std::vector<SceneObject>& out) const {
    // Iterative pre-order walk: bounded stack usage and cycle-safe.
    std::vector<ObjectId> pending;
    std::unordered_set<std::uint64_t> visited;
    pending.push_back(id);
    while (!pending.empty()) {
        const ObjectId current = pending.back();
        pending.pop_back();
        if (!current.is_valid() || !visited.insert(current.value).second) {
            continue;
        }
        const SceneObject* obj = find_object(current);
        if (obj == nullptr) {
            continue;
        }
        out.push_back(*obj);
        if (const auto* grp = std::get_if<GroupGeometry>(&obj->geometry)) {
            for (auto it = grp->children.rbegin(); it != grp->children.rend(); ++it) {
                pending.push_back(*it);
            }
        }
    }
}

Expected<Document::RemovedSubtree> Document::remove_object(ObjectId id) {
    if (id == root_id_ || !id.is_valid()) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Cannot remove root or invalid ID"});
    }
    const SceneObject* target = find_object(id);
    if (target == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found"});
    }

    RemovedSubtree removed;
    removed.parent_id = target->parent_id;

    SceneObject* parent = find_object_mut(target->parent_id);
    if (parent == nullptr || !parent->is_group()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Parent group not found"});
    }
    auto& children = std::get<GroupGeometry>(parent->geometry).children;
    const auto it = std::find(children.begin(), children.end(), id);
    if (it == children.end()) {
        return Unexpected(
            Error{ErrorCode::InvalidState, "Object is missing from its parent's children"});
    }
    removed.index_in_parent = static_cast<std::size_t>(std::distance(children.begin(), it));

    // Snapshot the subtree before mutating the tree so a failed allocation leaves it intact.
    collect_subtree(id, removed.objects);
    children.erase(it);
    for (const auto& obj : removed.objects) {
        objects_.erase(obj.id.value);
    }

    return removed;
}

Expected<void> Document::reorder_object(ObjectId id, bool to_front) {
    if (!id.is_valid() || id == root_id_) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Cannot reorder root or invalid ID"});
    }
    const SceneObject* target = find_object(id);
    if (target == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for reordering"});
    }
    SceneObject* parent = find_object_mut(target->parent_id);
    if (parent == nullptr || !parent->is_group()) {
        return Unexpected(Error{ErrorCode::NotFound, "Parent group not found"});
    }
    auto& children = std::get<GroupGeometry>(parent->geometry).children;
    const auto it = std::find(children.begin(), children.end(), id);
    if (it == children.end()) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not in parent children"});
    }
    children.erase(it);
    if (to_front) {
        children.push_back(id);
    } else {
        children.insert(children.begin(), id);
    }
    return {};
}

const SceneObject* Document::find_object(ObjectId id) const noexcept {
    const auto it = objects_.find(id.value);
    if (it == objects_.end()) {
        return nullptr;
    }
    return &it->second;
}

SceneObject* Document::find_object_mut(ObjectId id) noexcept {
    const auto it = objects_.find(id.value);
    if (it == objects_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::size_t Document::total_path_nodes() const noexcept {
    std::size_t total = 0;
    for (const auto& [id, obj] : objects_) {
        if (const auto* path = std::get_if<PathData>(&obj.geometry)) {
            total += path->node_count();
        }
    }
    return total;
}

Rect Document::object_bounds(ObjectId id) const noexcept {
    return object_bounds_impl(id, 0);
}

Rect Document::object_bounds_impl(ObjectId id, std::size_t depth) const noexcept {
    if (depth > kMaxTraversalDepth) {
        return {};
    }
    const SceneObject* obj = find_object(id);
    if (obj == nullptr) {
        return {};
    }
    Rect local{};
    if (const auto* grp = std::get_if<GroupGeometry>(&obj->geometry)) {
        std::optional<Rect> acc;
        for (const ObjectId child_id : grp->children) {
            const Rect child = object_bounds_impl(child_id, depth + 1);
            acc = acc ? acc->united(child) : child;
        }
        local = acc.value_or(Rect{});
    } else {
        local = obj->local_bounds();
    }
    return obj->transform.apply_bounds(local);
}

void Document::set_gradient(GradientVariant gradient) {
    const std::string target_id =
        std::visit([](const auto& g) -> const std::string& { return g.id; }, gradient);
    if (target_id.empty()) {
        return;
    }
    const auto it = gradient_index_.find(target_id);
    if (it != gradient_index_.end()) {
        gradients_[it->second] = std::move(gradient);
        return;
    }
    gradients_.push_back(std::move(gradient));
    try {
        gradient_index_.emplace(target_id, gradients_.size() - 1U);
    } catch (...) {
        gradients_.pop_back();
        throw;
    }
}

const GradientVariant* Document::find_gradient(std::string_view id) const noexcept {
    const auto it = gradient_index_.find(std::string(id));
    if (it == gradient_index_.end() || it->second >= gradients_.size()) {
        return nullptr;
    }
    return &gradients_[it->second];
}

}  // namespace ichnos::core
