#include "ichnos/core/document.hpp"

#include <algorithm>
#include <variant>

namespace ichnos::core {

Document::Document() {
    SceneObject root;
    root.id = root_id_;
    root.name = "Root";
    root.geometry = GroupGeometry{};
    objects_.emplace(root_id_.value, std::move(root));
}

void Document::set_dimensions(double width, double height, ViewBox vb) {
    width_ = width;
    height_ = height;
    view_box_ = vb;
}

Expected<ObjectId> Document::add_object(SceneObject obj, ObjectId parent_id) {
    if (!obj.id.is_valid()) {
        obj.id = allocate_id();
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
    SceneObject* parent = find_object_mut(parent_id);
    if (parent == nullptr || !parent->is_group()) {
        return Unexpected(Error{ErrorCode::NotFound, "Parent group not found"});
    }

    obj.parent_id = parent_id;
    auto& children = std::get<GroupGeometry>(parent->geometry).children;
    const std::size_t insert_pos =
        index.has_value() ? std::min(*index, children.size()) : children.size();
    children.insert(children.begin() + static_cast<std::ptrdiff_t>(insert_pos), obj.id);

    const std::uint64_t key = obj.id.value;
    ensure_min_next_id(key);
    objects_.emplace(key, std::move(obj));
    return {};
}

void Document::collect_subtree(ObjectId id, std::vector<SceneObject>& out) const {
    const SceneObject* obj = find_object(id);
    if (obj == nullptr) {
        return;
    }
    out.push_back(*obj);
    if (const auto* grp = std::get_if<GroupGeometry>(&obj->geometry)) {
        for (const ObjectId child_id : grp->children) {
            collect_subtree(child_id, out);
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
    if (parent != nullptr && parent->is_group()) {
        auto& children = std::get<GroupGeometry>(parent->geometry).children;
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i] == id) {
                removed.index_in_parent = i;
                children.erase(children.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }

    collect_subtree(id, removed.objects);
    for (const auto& obj : removed.objects) {
        objects_.erase(obj.id.value);
    }

    return removed;
}

Expected<void> Document::reorder_object(ObjectId id, bool to_front) {
    const SceneObject* target = find_object(id);
    if (target == nullptr || id == root_id_) {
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
    const SceneObject* obj = find_object(id);
    if (obj == nullptr) {
        return {};
    }
    Rect local{};
    if (const auto* grp = std::get_if<GroupGeometry>(&obj->geometry)) {
        std::optional<Rect> acc;
        for (const ObjectId child_id : grp->children) {
            const Rect child = object_bounds(child_id);
            acc = acc ? acc->united(child) : child;
        }
        local = acc.value_or(Rect{});
    } else {
        local = obj->local_bounds();
    }
    return obj->transform.apply_bounds(local);
}

void Document::set_gradient(GradientVariant gradient) {
    const std::string& target_id =
        std::visit([](const auto& g) -> const std::string& { return g.id; }, gradient);
    for (auto& existing : gradients_) {
        const std::string& existing_id =
            std::visit([](const auto& g) -> const std::string& { return g.id; }, existing);
        if (existing_id == target_id) {
            existing = std::move(gradient);
            return;
        }
    }
    gradients_.push_back(std::move(gradient));
}

const GradientVariant* Document::find_gradient(std::string_view id) const noexcept {
    for (const auto& g : gradients_) {
        const std::string& g_id =
            std::visit([](const auto& item) -> const std::string& { return item.id; }, g);
        if (g_id == id) {
            return &g;
        }
    }
    return nullptr;
}

}  // namespace ichnos::core
