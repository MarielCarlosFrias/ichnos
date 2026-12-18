#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ichnos/core/document.hpp"
#include "ichnos/core/error.hpp"

namespace ichnos::core {

/// Abstract reversible operation on a Document.
class ICommand {
public:
    virtual ~ICommand() = default;

    [[nodiscard]] virtual std::string description() const = 0;
    [[nodiscard]] virtual Expected<void> execute(Document& doc) = 0;
    [[nodiscard]] virtual Expected<void> undo(Document& doc) = 0;
};

/// Unlimited undo/redo command stack.
class CommandHistory {
public:
    [[nodiscard]] Expected<void> execute(Document& doc, std::unique_ptr<ICommand> cmd);

    /// Executes `cmd`, merging it into the immediately preceding command when
    /// that command carries the same non-empty `key` and sits at the top of the
    /// stack (no pending redo). Continuous edits (slider drags, spin repeats)
    /// collapse into a single undoable step instead of one entry per tick: the
    /// merged-away command is undone first, so undoing the result returns to the
    /// pre-edit state. A different key (or a non-coalesced command in between)
    /// never merges, so an unrelated edit is never clobbered.
    [[nodiscard]] Expected<void> execute_coalesced(Document& doc, std::unique_ptr<ICommand> cmd,
                                                   std::string key);

    [[nodiscard]] bool can_undo() const noexcept {
        return cursor_ > 0;
    }

    [[nodiscard]] bool can_redo() const noexcept {
        return cursor_ < commands_.size();
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return commands_.size();
    }

    [[nodiscard]] std::size_t cursor() const noexcept {
        return cursor_;
    }

    [[nodiscard]] std::string undo_description() const;
    [[nodiscard]] std::string redo_description() const;

    [[nodiscard]] Expected<void> undo(Document& doc);
    [[nodiscard]] Expected<void> redo(Document& doc);

    void clear() noexcept {
        commands_.clear();
        keys_.clear();
        cursor_ = 0;
    }

private:
    std::vector<std::unique_ptr<ICommand>> commands_;
    std::vector<std::string> keys_;  ///< Parallel to commands_; empty = not coalescable.
    std::size_t cursor_{0};
};

/// Adds a SceneObject to a Document.
class AddObjectCommand final : public ICommand {
public:
    AddObjectCommand(SceneObject obj, ObjectId parent_id = {});

    [[nodiscard]] ObjectId created_id() const noexcept {
        return object_.id;
    }

    [[nodiscard]] std::string description() const override {
        return "Add object";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    SceneObject object_;
    ObjectId parent_id_;
};

/// Deletes a SceneObject (and its subtree if a group) from a Document.
class DeleteObjectCommand final : public ICommand {
public:
    explicit DeleteObjectCommand(ObjectId id) : target_id_(id) {}

    [[nodiscard]] std::string description() const override {
        return "Delete object";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    std::optional<Document::RemovedSubtree> snapshot_;
};

/// Replaces the Style of an existing object.
class ModifyStyleCommand final : public ICommand {
public:
    ModifyStyleCommand(ObjectId id, Style new_style)
        : target_id_(id), new_style_(std::move(new_style)) {}

    [[nodiscard]] std::string description() const override {
        return "Modify style";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    Style new_style_;
    std::optional<Style> old_style_;
};

/// Replaces the Transform of an existing object.
class ModifyTransformCommand final : public ICommand {
public:
    ModifyTransformCommand(ObjectId id, Transform new_transform)
        : target_id_(id), new_transform_(new_transform) {}

    [[nodiscard]] std::string description() const override {
        return "Transform object";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    Transform new_transform_;
    std::optional<Transform> old_transform_;
};

/// Replaces the PathData of an existing Path object.
class ModifyPathCommand final : public ICommand {
public:
    ModifyPathCommand(ObjectId id, PathData new_path)
        : target_id_(id), new_path_(std::move(new_path)) {}

    [[nodiscard]] std::string description() const override {
        return "Edit path";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    PathData new_path_;
    std::optional<PathData> old_path_;
};

/// Renames an existing object.
class RenameObjectCommand final : public ICommand {
public:
    RenameObjectCommand(ObjectId id, std::string new_name)
        : target_id_(id), new_name_(std::move(new_name)) {}

    [[nodiscard]] std::string description() const override {
        return "Rename object";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    std::string new_name_;
    std::optional<std::string> old_name_;
};

/// Toggles the visibility and lock flags of an existing object.
class SetFlagsCommand final : public ICommand {
public:
    SetFlagsCommand(ObjectId id, bool visible, bool locked)
        : target_id_(id), new_visible_(visible), new_locked_(locked) {}

    [[nodiscard]] std::string description() const override {
        return "Set object flags";
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    ObjectId target_id_;
    bool new_visible_{true};
    bool new_locked_{false};
    std::optional<std::pair<bool, bool>> old_flags_;
};

/// Executes multiple sub-commands as a single atomic undoable step.
class CompoundCommand final : public ICommand {
public:
    CompoundCommand(std::string desc, std::vector<std::unique_ptr<ICommand>> steps)
        : description_(std::move(desc)), steps_(std::move(steps)) {}

    [[nodiscard]] std::string description() const override {
        return description_;
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    std::string description_;
    std::vector<std::unique_ptr<ICommand>> steps_;
};

/// Moves one or more object subtrees into a new parent group as a single
/// atomic, undoable step. Each subtree (root + descendants) is preserved and
/// re-inserted under `new_parent`; undo restores every subtree to its former
/// parent and index. Used by group/ungroup operations.
class ReparentSubtreesCommand final : public ICommand {
public:
    ReparentSubtreesCommand(std::vector<ObjectId> ids, ObjectId new_parent,
                            std::string description)
        : ids_(std::move(ids)),
          new_parent_(new_parent),
          description_(std::move(description)) {}

    [[nodiscard]] std::string description() const override {
        return description_;
    }

    [[nodiscard]] Expected<void> execute(Document& doc) override;
    [[nodiscard]] Expected<void> undo(Document& doc) override;

private:
    struct Saved {
        ObjectId old_parent{};
        std::size_t old_index{0};
        std::vector<SceneObject> subtree;  ///< Pre-order snapshot, root first.

        [[nodiscard]] ObjectId root() const {
            return subtree.empty() ? ObjectId{} : subtree.front().id;
        }
    };

    // Restores every already-moved subtree to its former place (execute failure).
    void rollback(Document& doc);

    std::vector<Saved> moved_;
    std::vector<ObjectId> ids_;
    ObjectId new_parent_{};
    std::string description_;
};

/// Re-inserts a removed subtree (pre-order snapshot) at `index` under
/// `parent_id`. Group children lists are rebuilt as descendants are inserted.
/// Exposed for commands that move subtrees around the tree.
[[nodiscard]] Expected<void> insert_removed_subtree(Document& doc,
                                                    const std::vector<SceneObject>& objects,
                                                    ObjectId parent_id,
                                                    std::optional<std::size_t> index);

}  // namespace ichnos::core
