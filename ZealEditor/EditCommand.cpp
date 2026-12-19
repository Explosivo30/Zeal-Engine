#include "EditCommand.h"

#include <utility>

EditTransformCommand::EditTransformCommand(std::string commandName, std::vector<Entry> entries, uint64_t mergeKey)
    : label(std::move(commandName)), items(std::move(entries)), mergeId(mergeKey) {}

void EditTransformCommand::Execute(Scene& scene) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        GameObject* object = scene.Find(items[i].objectId);
        if (object != nullptr) {
            object->transform = items[i].after;
            scene.MarkTransformDirty(object->id);
        }
    }
}

void EditTransformCommand::Undo(Scene& scene) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        GameObject* object = scene.Find(items[i].objectId);
        if (object != nullptr) {
            object->transform = items[i].before;
            scene.MarkTransformDirty(object->id);
        }
    }
}

bool EditTransformCommand::MergeWith(const IEditCommand& newer) {
    if (mergeId == 0 || newer.MergeKey() != mergeId) {
        return false;
    }
    const EditTransformCommand* other = dynamic_cast<const EditTransformCommand*>(&newer);
    if (other == nullptr || other->items.size() != items.size()) {
        return false;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].objectId != other->items[i].objectId) {
            return false;
        }
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        items[i].after = other->items[i].after;
    }
    return true;
}

ModifyObjectsCommand::ModifyObjectsCommand(std::string commandName, std::vector<ObjectDelta> deltas, uint64_t mergeKey)
    : label(std::move(commandName)), items(std::move(deltas)), mergeId(mergeKey) {}

void ModifyObjectsCommand::Execute(Scene& scene) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].afterJson.empty()) {
            continue;
        }
        GameObject decoded = Scene::DecodeObjectJson(items[i].afterJson);
        scene.Upsert(std::move(decoded));
    }
}

void ModifyObjectsCommand::Undo(Scene& scene) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].beforeJson.empty()) {
            continue;
        }
        GameObject decoded = Scene::DecodeObjectJson(items[i].beforeJson);
        scene.Upsert(std::move(decoded));
    }
}

bool ModifyObjectsCommand::MergeWith(const IEditCommand& newer) {
    if (mergeId == 0 || newer.MergeKey() != mergeId) {
        return false;
    }
    const ModifyObjectsCommand* other = dynamic_cast<const ModifyObjectsCommand*>(&newer);
    if (other == nullptr || other->items.size() != items.size()) {
        return false;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].objectId != other->items[i].objectId) {
            return false;
        }
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        items[i].afterJson = other->items[i].afterJson;
    }
    return true;
}

SceneSnapshotCommand::SceneSnapshotCommand(std::string commandName,
                                           Scene beforeState,
                                           Scene afterState,
                                           std::vector<uint32_t> beforeSel,
                                           std::vector<uint32_t> afterSel)
    : label(std::move(commandName)),
      beforeScene(std::move(beforeState)),
      afterScene(std::move(afterState)),
      beforeSelection(std::move(beforeSel)),
      afterSelection(std::move(afterSel)) {}

void SceneSnapshotCommand::Execute(Scene& scene) {
    scene = afterScene;
}

void SceneSnapshotCommand::Undo(Scene& scene) {
    scene = beforeScene;
}

CommandHistory::CommandHistory(std::size_t maxDepth)
    : limit(maxDepth > 0 ? maxDepth : kDefaultMaxDepth) {}

void CommandHistory::Execute(std::unique_ptr<IEditCommand> command, Scene& scene) {
    if (!command) {
        return;
    }
    command->Execute(scene);
    PushExecuted(std::move(command));
}

void CommandHistory::PushExecuted(std::unique_ptr<IEditCommand> command) {
    if (!command) {
        return;
    }
    redoStack.clear();
    if (!mergeBlocked && !undoStack.empty() && undoStack.back()->MergeWith(*command)) {
        return;
    }
    mergeBlocked = false;
    undoStack.push_back(std::move(command));
    TrimToLimit();
}

bool CommandHistory::Undo(Scene& scene, std::vector<uint32_t>* outSelection, bool* outHasSelection) {
    if (undoStack.empty()) {
        return false;
    }
    std::unique_ptr<IEditCommand> command = std::move(undoStack.back());
    undoStack.pop_back();
    command->Undo(scene);
    if (outHasSelection != nullptr) {
        *outHasSelection = command->HasSelectionOverride();
    }
    if (outSelection != nullptr && command->HasSelectionOverride()) {
        *outSelection = command->SelectionAfterUndo();
    }
    redoStack.push_back(std::move(command));
    mergeBlocked = true;
    return true;
}

bool CommandHistory::Redo(Scene& scene, std::vector<uint32_t>* outSelection, bool* outHasSelection) {
    if (redoStack.empty()) {
        return false;
    }
    std::unique_ptr<IEditCommand> command = std::move(redoStack.back());
    redoStack.pop_back();
    command->Execute(scene);
    if (outHasSelection != nullptr) {
        *outHasSelection = command->HasSelectionOverride();
    }
    if (outSelection != nullptr && command->HasSelectionOverride()) {
        *outSelection = command->SelectionAfterExecute();
    }
    undoStack.push_back(std::move(command));
    TrimToLimit();
    mergeBlocked = true;
    return true;
}

void CommandHistory::Clear() {
    undoStack.clear();
    redoStack.clear();
    mergeBlocked = false;
}

uint64_t CommandHistory::MakeMergeKey(uint32_t objectId, uint32_t fieldTag) {
    const uint64_t key = (static_cast<uint64_t>(objectId) << 32) | static_cast<uint64_t>(fieldTag);
    return key == 0 ? 1ULL : key;
}

void CommandHistory::TrimToLimit() {
    while (undoStack.size() > limit) {
        undoStack.erase(undoStack.begin());
    }
}
