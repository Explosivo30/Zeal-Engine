#pragma once

#include "../EngineRuntimeZeal/Scene.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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

// Undoable creation of one or more objects (with optional side-effect deltas such as clearing other main cameras)
class CreateObjectsCommand final : public IEditCommand {
public:
    CreateObjectsCommand(std::string commandName,
                         std::vector<std::string> createdObjectJsons,
                         std::vector<uint32_t> createdObjectIds,
                         std::vector<ModifyObjectsCommand::ObjectDelta> sideEffectDeltas,
                         std::vector<uint32_t> beforeSel,
                         std::vector<uint32_t> afterSel);

    static std::unique_ptr<CreateObjectsCommand> FromSceneObjects(
        std::string commandName,
        const Scene& scene,
        const std::vector<uint32_t>& createdIds,
        std::vector<ModifyObjectsCommand::ObjectDelta> sideEffectDeltas,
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
    std::vector<std::string> objectJsons;
    std::vector<uint32_t> objectIds;
    std::vector<ModifyObjectsCommand::ObjectDelta> sideEffects;
    std::vector<uint32_t> beforeSelection;
    std::vector<uint32_t> afterSelection;
};

// Undoable deletion of one or more object subtrees (preserving removed objects, cleared script refs, and day/night links)
class DeleteObjectsCommand final : public IEditCommand {
public:
    struct Capture {
        std::vector<std::string> removedObjectJsons;
        std::vector<uint32_t> removedIds;
        std::vector<std::pair<uint32_t, std::string>> affectedRefHoldersBefore;
        DayNightCycle beforeDayNight;
    };

    static Capture CaptureBeforeDelete(const Scene& scene, const std::vector<uint32_t>& rootIds);

    static std::unique_ptr<DeleteObjectsCommand> FinalizeAfterDelete(
        std::string commandName,
        const Capture& capture,
        const Scene& sceneAfter,
        std::vector<uint32_t> beforeSel,
        std::vector<uint32_t> afterSel);

    DeleteObjectsCommand(std::string commandName,
                         std::vector<std::string> removedObjectJsons,
                         std::vector<uint32_t> removedObjectIds,
                         std::vector<ModifyObjectsCommand::ObjectDelta> refFixDeltas,
                         std::optional<DayNightCycle> beforeCycle,
                         std::optional<DayNightCycle> afterCycle,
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
    std::vector<std::string> removedJsons;
    std::vector<uint32_t> removedIds;
    std::vector<ModifyObjectsCommand::ObjectDelta> refFixes;
    std::optional<DayNightCycle> beforeDayNight;
    std::optional<DayNightCycle> afterDayNight;
    std::vector<uint32_t> beforeSelection;
    std::vector<uint32_t> afterSelection;
};

// Undoable reparenting preserving local transforms before/after
class ReparentObjectsCommand final : public IEditCommand {
public:
    struct Entry {
        uint32_t objectId = 0;
        uint32_t beforeParent = 0;
        Transform beforeTransform;
        uint32_t afterParent = 0;
        Transform afterTransform;
    };

    ReparentObjectsCommand(std::string commandName, std::vector<Entry> entries);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;

private:
    std::string label;
    std::vector<Entry> items;
};

// Undoable scene lighting / view / day-night metadata edit with optional drag merging
class ModifySceneSettingsCommand final : public IEditCommand {
public:
    ModifySceneSettingsCommand(std::string commandName,
                               std::optional<SceneLighting> beforeLight,
                               std::optional<SceneLighting> afterLight,
                               std::optional<SceneView> beforeViewState,
                               std::optional<SceneView> afterViewState,
                               uint64_t mergeKey = 0);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;
    uint64_t MergeKey() const override { return mergeId; }
    bool MergeWith(const IEditCommand& newer) override;

private:
    std::string label;
    std::optional<SceneLighting> beforeLighting;
    std::optional<SceneLighting> afterLighting;
    std::optional<SceneView> beforeView;
    std::optional<SceneView> afterView;
    uint64_t mergeId = 0;
};

// Compact delta command storing only added/removed/modified objects and changed scene settings.
// CreateFromDiff returns nullptr if nothing actually changed (preventing empty history entries).
class SceneDiffCommand final : public IEditCommand {
public:
    static std::unique_ptr<SceneDiffCommand> CreateFromDiff(
        std::string commandName,
        const Scene& beforeState,
        const Scene& afterState,
        std::vector<uint32_t> beforeSel,
        std::vector<uint32_t> afterSel);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool HasSelectionOverride() const override { return true; }
    std::vector<uint32_t> SelectionAfterExecute() const override { return afterSelection; }
    std::vector<uint32_t> SelectionAfterUndo() const override { return beforeSelection; }

    std::size_t AddedCount() const { return addedJsons.size(); }
    std::size_t RemovedCount() const { return removedJsons.size(); }
    std::size_t ModifiedCount() const { return modifiedObjects.size(); }

private:
    std::string label;
    std::vector<std::string> addedJsons;
    std::vector<uint32_t> addedIds;
    std::vector<std::string> removedJsons;
    std::vector<uint32_t> removedIds;
    std::vector<ModifyObjectsCommand::ObjectDelta> modifiedObjects;
    std::optional<SceneLighting> beforeLighting;
    std::optional<SceneLighting> afterLighting;
    std::optional<DayNightCycle> beforeDayNight;
    std::optional<DayNightCycle> afterDayNight;
    std::optional<SceneView> beforeView;
    std::optional<SceneView> afterView;
    std::vector<uint32_t> beforeSelection;
    std::vector<uint32_t> afterSelection;
};

// Undoable CSG group mutation with version tracking for safe per-group Undo/Redo in Collab
class ModifyCsgGroupCommand final : public IEditCommand {
public:
    ModifyCsgGroupCommand(uint32_t groupId,
                          CsgGroupComponent beforeGroup,
                          CsgGroupComponent afterGroup,
                          std::string commandName);

    std::string Name() const override { return label; }
    void Execute(Scene& scene) override;
    void Undo(Scene& scene) override;

    uint32_t GroupId() const { return groupObjectId; }
    const CsgGroupComponent& BeforeGroup() const { return before; }
    const CsgGroupComponent& AfterGroup() const { return after; }
    void SetBeforeVersion(uint64_t version) { before.version = version; }
    void SetAfterVersion(uint64_t version) { after.version = version; }

private:
    uint32_t groupObjectId = 0;
    CsgGroupComponent before;
    CsgGroupComponent after;
    std::string label;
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

    IEditCommand* PeekUndo() { return undoStack.empty() ? nullptr : undoStack.back().get(); }
    const IEditCommand* PeekUndo() const { return undoStack.empty() ? nullptr : undoStack.back().get(); }
    IEditCommand* PeekRedo() { return redoStack.empty() ? nullptr : redoStack.back().get(); }
    const IEditCommand* PeekRedo() const { return redoStack.empty() ? nullptr : redoStack.back().get(); }
    std::unique_ptr<IEditCommand> PopUndo();
    std::unique_ptr<IEditCommand> PopRedo();
    void PushRedo(std::unique_ptr<IEditCommand> command);
    void PushUndoDirect(std::unique_ptr<IEditCommand> command);
    void RebaseCsgUndoVersion(uint32_t groupId, uint64_t expectedOldVersion, uint64_t newVersion);
    void RebaseCsgRedoVersion(uint32_t groupId, uint64_t expectedOldVersion, uint64_t newVersion);

    // Helper to build a stable non-zero merge key from an object id and field tag
    static uint64_t MakeMergeKey(uint32_t objectId, uint32_t fieldTag);

private:
    void TrimToLimit();

    std::vector<std::unique_ptr<IEditCommand>> undoStack;
    std::vector<std::unique_ptr<IEditCommand>> redoStack;
    std::size_t limit = kDefaultMaxDepth;
    bool mergeBlocked = false;
};
