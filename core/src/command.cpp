#include "ichnos/core/command.hpp"

#include <algorithm>
#include <optional>
#include <variant>

namespace ichnos::core {

Expected<void> CommandHistory::execute(Document& doc, std::unique_ptr<ICommand> cmd) {
    if (!cmd) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Null command"});
    }
    auto res = cmd->execute(doc);
    if (!res) {
        return res;
    }
    if (cursor_ < commands_.size()) {
        commands_.erase(commands_.begin() + static_cast<std::ptrdiff_t>(cursor_), commands_.end());
        keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(cursor_), keys_.end());
    }
    commands_.push_back(std::move(cmd));
    keys_.emplace_back();
    cursor_ = commands_.size();
    return {};
}

Expected<void> CommandHistory::execute_coalesced(Document& doc, std::unique_ptr<ICommand> cmd,
                                                 std::string key) {
    if (!cmd) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Null command"});
    }
    if (key.empty()) {
        return execute(doc, std::move(cmd));
    }
    // Merge only at the top of the stack (no pending redo) when the previous
    // command was coalesced with the same key. keys_ stays parallel to
    // commands_, so a non-coalesced command in between (empty key) blocks the
    // merge and an unrelated edit is never undone.
    const bool can_merge = cursor_ == commands_.size() && !commands_.empty() &&
                           keys_.size() == commands_.size() && keys_.back() == key;
    std::unique_ptr<ICommand> merged_away;
    std::string merged_away_key;
    if (can_merge) {
        merged_away = std::move(commands_.back());
        merged_away_key = std::move(keys_.back());
        keys_.pop_back();
        if (auto und = merged_away->undo(doc); !und) {
            // Could not roll back: restore the stack and fail cleanly.
            commands_.push_back(std::move(merged_away));
            keys_.push_back(std::move(merged_away_key));
            return und;
        }
        commands_.pop_back();
        cursor_ = commands_.size();
    } else {
        if (cursor_ < commands_.size()) {
            commands_.erase(commands_.begin() + static_cast<std::ptrdiff_t>(cursor_),
                            commands_.end());
            keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(cursor_), keys_.end());
        }
    }
    auto res = cmd->execute(doc);
    if (!res) {
        if (merged_away) {
            // The replacement failed: re-apply the merged-away command so the
            // document and history are exactly as they were before the call.
            (void)merged_away->execute(doc);
            commands_.push_back(std::move(merged_away));
            keys_.push_back(std::move(merged_away_key));
            cursor_ = commands_.size();
        }
        return res;
    }
    commands_.push_back(std::move(cmd));
    keys_.push_back(std::move(key));
    cursor_ = commands_.size();
    return {};
}

std::string CommandHistory::undo_description() const {
    if (!can_undo()) {
        return {};
    }
    return commands_[cursor_ - 1]->description();
}

std::string CommandHistory::redo_description() const {
    if (!can_redo()) {
        return {};
    }
    return commands_[cursor_]->description();
}

Expected<void> CommandHistory::undo(Document& doc) {
    if (!can_undo()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Nothing to undo"});
    }
    auto res = commands_[cursor_ - 1]->undo(doc);
    if (!res) {
        return res;
    }
    --cursor_;
    return {};
}

Expected<void> CommandHistory::redo(Document& doc) {
    if (!can_redo()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Nothing to redo"});
    }
    auto res = commands_[cursor_]->execute(doc);
    if (!res) {
        return res;
    }
    ++cursor_;
    return {};
}

AddObjectCommand::AddObjectCommand(SceneObject obj, ObjectId parent_id)
    : object_(std::move(obj)), parent_id_(parent_id) {}

Expected<void> AddObjectCommand::execute(Document& doc) {
    if (!object_.id.is_valid()) {
        object_.id = doc.allocate_id();
    }
    const ObjectId target_parent = parent_id_.is_valid() ? parent_id_ : doc.root_id();
    parent_id_ = target_parent;
    return doc.insert_object_at(object_, target_parent, std::nullopt);
}

Expected<void> AddObjectCommand::undo(Document& doc) {
    auto res = doc.remove_object(object_.id);
    if (!res) {
        return Unexpected(res.error());
    }
    return {};
}

Expected<void> DeleteObjectCommand::execute(Document& doc) {
    auto res = doc.remove_object(target_id_);
    if (!res) {
        return Unexpected(res.error());
    }
    snapshot_ = std::move(*res);
    return {};
}

Expected<void> DeleteObjectCommand::undo(Document& doc) {
    if (!snapshot_.has_value() || snapshot_->objects.empty()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Missing delete snapshot"});
    }
    // Pre-order: objects[0] is the subtree root; insert it at its original parent index,
    // then clear children vectors of groups before inserting their descendants in order.
    for (std::size_t i = 0; i < snapshot_->objects.size(); ++i) {
        SceneObject copy = snapshot_->objects[i];
        if (auto* grp = std::get_if<GroupGeometry>(&copy.geometry)) {
            grp->children.clear();
        }
        const ObjectId p_id = (i == 0) ? snapshot_->parent_id : copy.parent_id;
        const std::optional<std::size_t> idx =
            (i == 0) ? std::optional<std::size_t>{snapshot_->index_in_parent} : std::nullopt;
        auto res = doc.insert_object_at(std::move(copy), p_id, idx);
        if (!res) {
            return res;
        }
    }
    return {};
}

Expected<void> ModifyStyleCommand::execute(Document& doc) {
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for style edit"});
    }
    if (!old_style_.has_value()) {
        old_style_ = obj->style;
    }
    obj->style = new_style_;
    return {};
}

Expected<void> ModifyStyleCommand::undo(Document& doc) {
    if (!old_style_.has_value()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Missing previous style"});
    }
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for style undo"});
    }
    obj->style = *old_style_;
    return {};
}

Expected<void> ModifyTransformCommand::execute(Document& doc) {
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for transform"});
    }
    if (!old_transform_.has_value()) {
        old_transform_ = obj->transform;
    }
    obj->transform = new_transform_;
    return {};
}

Expected<void> ModifyTransformCommand::undo(Document& doc) {
    if (!old_transform_.has_value()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Missing previous transform"});
    }
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for transform undo"});
    }
    obj->transform = *old_transform_;
    return {};
}

Expected<void> ModifyPathCommand::execute(Document& doc) {
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for path edit"});
    }
    auto* path = std::get_if<PathData>(&obj->geometry);
    if (path == nullptr) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Target object is not a path"});
    }
    if (!old_path_.has_value()) {
        old_path_ = *path;
    }
    *path = new_path_;
    return {};
}

Expected<void> ModifyPathCommand::undo(Document& doc) {
    if (!old_path_.has_value()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Missing previous path"});
    }
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for path undo"});
    }
    auto* path = std::get_if<PathData>(&obj->geometry);
    if (path == nullptr) {
        return Unexpected(Error{ErrorCode::InvalidArgument, "Target object is not a path"});
    }
    *path = *old_path_;
    return {};
}

Expected<void> RenameObjectCommand::execute(Document& doc) {
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for rename"});
    }
    if (!old_name_.has_value()) {
        old_name_ = obj->name;
    }
    obj->name = new_name_;
    return {};
}

Expected<void> RenameObjectCommand::undo(Document& doc) {
    if (!old_name_.has_value()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Missing previous name"});
    }
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for rename undo"});
    }
    obj->name = *old_name_;
    return {};
}

Expected<void> SetFlagsCommand::execute(Document& doc) {
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for SetFlagsCommand"});
    }
    if (!old_flags_.has_value()) {
        old_flags_ = std::make_pair(obj->visible, obj->locked);
    }
    obj->visible = new_visible_;
    obj->locked = new_locked_;
    return {};
}

Expected<void> SetFlagsCommand::undo(Document& doc) {
    if (!old_flags_.has_value()) {
        return Unexpected(Error{ErrorCode::InvalidState, "SetFlagsCommand was never executed"});
    }
    SceneObject* obj = doc.find_object_mut(target_id_);
    if (obj == nullptr) {
        return Unexpected(Error{ErrorCode::NotFound, "Object not found for SetFlagsCommand"});
    }
    obj->visible = old_flags_->first;
    obj->locked = old_flags_->second;
    return {};
}

Expected<void> CompoundCommand::execute(Document& doc) {
    std::size_t completed = 0;
    for (auto& step : steps_) {
        auto res = step->execute(doc);
        if (!res) {
            for (std::size_t i = completed; i > 0; --i) {
                (void)steps_[i - 1]->undo(doc);
            }
            return res;
        }
        ++completed;
    }
    return {};
}

Expected<void> CompoundCommand::undo(Document& doc) {
    for (std::size_t i = steps_.size(); i > 0; --i) {
        auto res = steps_[i - 1]->undo(doc);
        if (!res) {
            return res;
        }
    }
    return {};
}

Expected<void> insert_removed_subtree(Document& doc, const std::vector<SceneObject>& objects,
                                      ObjectId parent_id, std::optional<std::size_t> index) {
    if (objects.empty()) {
        return Unexpected(Error{ErrorCode::InvalidState, "Empty subtree"});
    }
    // Pre-order: objects[0] is the subtree root. Insert it at the target index,
    // then each descendant under its (already re-inserted) parent. Children are
    // re-appended by insert_object_at(); a stale children list would duplicate.
    for (std::size_t i = 0; i < objects.size(); ++i) {
        SceneObject copy = objects[i];
        if (auto* grp = std::get_if<GroupGeometry>(&copy.geometry)) {
            grp->children.clear();
        }
        const ObjectId target_parent = (i == 0) ? parent_id : copy.parent_id;
        const std::optional<std::size_t> target_index =
            (i == 0) ? index : std::nullopt;
        auto res = doc.insert_object_at(std::move(copy), target_parent, target_index);
        if (!res) {
            return res;
        }
    }
    return {};
}

Expected<void> ReparentSubtreesCommand::execute(Document& doc) {
    moved_.clear();
    for (const ObjectId id : ids_) {
        auto removed = doc.remove_object(id);
        if (!removed) {
            rollback(doc);
            return Unexpected(removed.error());
        }
        Saved saved;
        saved.subtree = std::move(removed->objects);
        saved.old_parent = removed->parent_id;
        saved.old_index = removed->index_in_parent;
        auto res = insert_removed_subtree(doc, saved.subtree, new_parent_, std::nullopt);
        if (!res) {
            rollback(doc);
            return res;
        }
        moved_.push_back(std::move(saved));
    }
    return {};
}

Expected<void> ReparentSubtreesCommand::undo(Document& doc) {
    for (std::size_t i = moved_.size(); i > 0; --i) {
        const Saved& saved = moved_[i - 1];
        const ObjectId root = saved.root();
        if (!root.is_valid()) {
            continue;
        }
        auto removed = doc.remove_object(root);
        if (!removed) {
            return Unexpected(removed.error());
        }
        auto res = insert_removed_subtree(doc, removed->objects, saved.old_parent,
                                          saved.old_index);
        if (!res) {
            return res;
        }
    }
    moved_.clear();
    return {};
}

void ReparentSubtreesCommand::rollback(Document& doc) {
    for (std::size_t i = moved_.size(); i > 0; --i) {
        const Saved& saved = moved_[i - 1];
        const ObjectId root = saved.root();
        if (!root.is_valid()) {
            continue;
        }
        auto removed = doc.remove_object(root);
        if (!removed) {
            continue;
        }
        (void)insert_removed_subtree(doc, removed->objects, saved.old_parent, saved.old_index);
    }
    moved_.clear();
}

}  // namespace ichnos::core
