#pragma once

#include "../EngineRuntimeZeal/Scene.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Base interface for undoable, mergeable editor commands
class IEditCommand {
public:
    virtual ~IEditCommand() = default;

    virtual std::string Name() const = 0;
    virtual void Execute(Scene& scene) = 0;
    virtual void Undo(Scene& scene) = 0;

    // Non-zero merge keys allow continuous drags to collapse into one undo step
    virtual uint64_t MergeKey() const { return 0; }
    virtual bool MergeWith(const IEditCommand& newer) {
        (void)newer;
        return false;
    }

    virtual bool HasSelectionOverride() const { return false; }
    virtual std::vector<uint32_t> SelectionAfterExecute() const { return {}; }
    virtual std::vector<uint32_t> SelectionAfterUndo() const { return {}; }
};

// Undoable transform edit supporting single or multi-object edits with drag merging
class EditTransformCommand final : public IEditCommand {
public:
    struct Entry {
        uint32_t objectId = 0;
        Transform before;
        Transform after;
    };

    EditTransformCommand(std::string commandName, std::vector<Entry> entries, uint64_t mergeKey = 0);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;
    uint64_t MergeKey() const override { return mergeId; }
    bool MergeWith(const IEditCommand& newer) override;

private:
    std::string label;
    std::vector<Entry> items;
    uint64_t mergeId = 0;
};

// Undoable JSON-backed object mutation for Inspector edits, multi-edit and Collab sync
class ModifyObjectsCommand final : public IEditCommand {
public:
    struct ObjectDelta {
        uint32_t objectId = 0;
        std::string beforeJson;
        std::string afterJson;
    };

    ModifyObjectsCommand(std::string commandName, std::vector<ObjectDelta> deltas, uint64_t mergeKey = 0);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;
    uint64_t MergeKey() const override { return mergeId; }
    bool MergeWith(const IEditCommand& newer) override;

private:
    std::string label;
    std::vector<ObjectDelta> items;
    uint64_t mergeId = 0;
};

// Named full-scene snapshot command used for structural operations and legacy Remember() calls
class SceneSnapshotCommand final : public IEditCommand {
public:
    SceneSnapshotCommand(std::string commandName,
                         Scene beforeState,
                         Scene afterState,
                         std::vector<uint32_t> beforeSel,
                         std::vector<uint32_t> afterSel);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool HasSelectionOverride() const override { return true; }
    std::vector<uint32_t> SelectionAfterExecute() const override { return afterSelection; }
    std::vector<uint32_t> SelectionAfterUndo() const override { return beforeSelection; }

private:
    std::string label;
    Scene beforeScene;
    Scene afterScene;
    std::vector<uint32_t> beforeSelection;
    std::vector<uint32_t> afterSelection;
};

// Manages the named Undo / Redo command stacks with merge-chain control
class CommandHistory {
public:
    static constexpr std::size_t kDefaultMaxDepth = 100;

    explicit CommandHistory(std::size_t maxDepth = kDefaultMaxDepth);

    void Execute(std::unique_ptr<IEditCommand> command, Scene& scene);
    void PushExecuted(std::unique_ptr<IEditCommand> command);
    bool Undo(Scene& scene, std::vector<uint32_t>* outSelection = nullptr, bool* outHasSelection = nullptr);
    bool Redo(Scene& scene, std::vector<uint32_t>* outSelection = nullptr, bool* outHasSelection = nullptr);

    void BreakMergeChain() { mergeBlocked = true; }
    void Clear();

    bool CanUndo() const { return !undoStack.empty(); }
    bool CanRedo() const { return !redoStack.empty(); }
    std::string UndoName() const { return undoStack.empty() ? std::string() : undoStack.back()->Name(); }
    std::string RedoName() const { return redoStack.empty() ? std::string() : redoStack.back()->Name(); }
    const std::vector<std::unique_ptr<IEditCommand>>& UndoStack() const { return undoStack; }
    const std::vector<std::unique_ptr<IEditCommand>>& RedoStack() const { return redoStack; }

    // Helper to build a stable non-zero merge key from an object id and field tag
    static uint64_t MakeMergeKey(uint32_t objectId, uint32_t fieldTag);

private:
    void TrimToLimit();

    std::vector<std::unique_ptr<IEditCommand>> undoStack;
    std::vector<std::unique_ptr<IEditCommand>> redoStack;
    std::size_t limit = kDefaultMaxDepth;
    bool mergeBlocked = false;
};
