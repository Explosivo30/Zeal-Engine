#include "../EngineRuntimeZeal/ZealConstants.h"
#include "EditCommand.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {

bool LightingEquals(const SceneLighting& a, const SceneLighting& b) {
    return a.position == b.position &&
           a.background == b.background &&
           a.ambientColor == b.ambientColor &&
           a.ambientIntensity == b.ambientIntensity;
}

bool DayNightEquals(const DayNightCycle& a, const DayNightCycle& b) {
    return a.enabled == b.enabled &&
           a.angle == b.angle &&
           a.duration == b.duration &&
           a.radius == b.radius &&
           a.sun == b.sun &&
           a.moon == b.moon &&
           a.sunVisual == b.sunVisual &&
           a.moonVisual == b.moonVisual;
}

bool SceneViewEquals(const SceneView& a, const SceneView& b) {
    return a.hasCamera == b.hasCamera &&
           a.showGrid == b.showGrid &&
           a.highlightSelection == b.highlightSelection &&
           a.showHelpers == b.showHelpers &&
           a.position == b.position &&
           a.yaw == b.yaw &&
           a.pitch == b.pitch &&
           a.fov == b.fov &&
           a.nearPlane == b.nearPlane &&
           a.farPlane == b.farPlane;
}

int HierarchyDepth(const Scene& scene, uint32_t id) {
    int depth = 0;
    const GameObject* cur = scene.Find(id);
    while (cur != nullptr && cur->parent != 0 && depth < ZealConstants::Scene::MaxHierarchyDepth) {
        cur = scene.Find(cur->parent);
        ++depth;
    }
    return depth;
}

// Sort objects parent-before-child so Scene::Upsert always finds existing parents
void SortIdsParentFirst(const Scene& scene, std::vector<uint32_t>& ids) {
    std::stable_sort(ids.begin(), ids.end(), [&](uint32_t a, uint32_t b) {
        return HierarchyDepth(scene, a) < HierarchyDepth(scene, b);
    });
}

// Upsert a batch of decoded objects in parent-before-child order so reparenting and subtree restores never fail validation
void UpsertDecodedParentFirst(Scene& scene, std::vector<GameObject>& decoded) {
    if (decoded.empty()) {
        return;
    }
    std::unordered_map<uint32_t, std::size_t> byId;
    byId.reserve(decoded.size());
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        byId[decoded[i].id] = i;
    }

    auto depthInBatch = [&](uint32_t id) {
        int depth = 0;
        uint32_t cur = id;
        while (depth < ZealConstants::Scene::MaxHierarchyDepth) {
            const auto it = byId.find(cur);
            if (it == byId.end()) {
                break;
            }
            const uint32_t parent = decoded[it->second].parent;
            if (parent == 0) {
                break;
            }
            cur = parent;
            ++depth;
        }
        return depth;
    };

    std::vector<std::size_t> order(decoded.size());
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return depthInBatch(decoded[a].id) < depthInBatch(decoded[b].id);
    });

    // If two objects swap parent-child roles, detaching modified objects to root before reattaching guarantees cycle-free upserts
    for (std::size_t idx : order) {
        GameObject& obj = decoded[idx];
        if (!scene.Upsert(obj)) {
            if (GameObject* existing = scene.Find(obj.id)) {
                existing->parent = 0;
            }
        }
    }
    for (std::size_t idx : order) {
        scene.Upsert(std::move(decoded[idx]));
    }
}

bool ObjectReferencesAny(const GameObject& object, const std::unordered_set<uint32_t>& targetIds) {
    for (const auto& scriptPair : object.scriptObjects) {
        for (const auto& fieldPair : scriptPair.second) {
            if (targetIds.count(fieldPair.second) > 0) {
                return true;
            }
        }
    }
    for (const auto& scriptPair : object.scriptFields) {
        for (const auto& fieldPair : scriptPair.second) {
            if (std::holds_alternative<GameObjectReference>(fieldPair.second) &&
                targetIds.count(std::get<GameObjectReference>(fieldPair.second).id) > 0) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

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
    std::vector<GameObject> decoded;
    decoded.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!items[i].afterJson.empty()) {
            decoded.push_back(Scene::DecodeObjectJson(items[i].afterJson));
        }
    }
    UpsertDecodedParentFirst(scene, decoded);
}

void ModifyObjectsCommand::Undo(Scene& scene) {
    std::vector<GameObject> decoded;
    decoded.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!items[i].beforeJson.empty()) {
            decoded.push_back(Scene::DecodeObjectJson(items[i].beforeJson));
        }
    }
    UpsertDecodedParentFirst(scene, decoded);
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

CreateObjectsCommand::CreateObjectsCommand(std::string commandName,
                                           std::vector<std::string> createdObjectJsons,
                                           std::vector<uint32_t> createdObjectIds,
                                           std::vector<ModifyObjectsCommand::ObjectDelta> sideEffectDeltas,
                                           std::vector<uint32_t> beforeSel,
                                           std::vector<uint32_t> afterSel)
    : label(std::move(commandName)),
      objectJsons(std::move(createdObjectJsons)),
      objectIds(std::move(createdObjectIds)),
      sideEffects(std::move(sideEffectDeltas)),
      beforeSelection(std::move(beforeSel)),
      afterSelection(std::move(afterSel)) {}

std::unique_ptr<CreateObjectsCommand> CreateObjectsCommand::FromSceneObjects(
    std::string commandName,
    const Scene& scene,
    const std::vector<uint32_t>& createdIds,
    std::vector<ModifyObjectsCommand::ObjectDelta> sideEffectDeltas,
    std::vector<uint32_t> beforeSel,
    std::vector<uint32_t> afterSel) {
    std::vector<uint32_t> sortedIds;
    std::unordered_set<uint32_t> seen;
    for (uint32_t id : createdIds) {
        if (id != 0 && scene.Find(id) != nullptr && seen.insert(id).second) {
            sortedIds.push_back(id);
        }
    }
    if (sortedIds.empty()) {
        return nullptr;
    }
    SortIdsParentFirst(scene, sortedIds);

    std::vector<std::string> jsons;
    jsons.reserve(sortedIds.size());
    for (uint32_t id : sortedIds) {
        jsons.push_back(Scene::EncodeObjectJson(*scene.Find(id)));
    }
    return std::make_unique<CreateObjectsCommand>(std::move(commandName), std::move(jsons), std::move(sortedIds),
                                                  std::move(sideEffectDeltas), std::move(beforeSel),
                                                  std::move(afterSel));
}

void CreateObjectsCommand::Execute(Scene& scene) {
    std::vector<GameObject> decoded;
    decoded.reserve(objectJsons.size());
    for (std::size_t i = 0; i < objectJsons.size(); ++i) {
        decoded.push_back(Scene::DecodeObjectJson(objectJsons[i]));
    }
    UpsertDecodedParentFirst(scene, decoded);

    for (std::size_t i = 0; i < sideEffects.size(); ++i) {
        if (!sideEffects[i].afterJson.empty()) {
            scene.Upsert(Scene::DecodeObjectJson(sideEffects[i].afterJson));
        }
    }
}

void CreateObjectsCommand::Undo(Scene& scene) {
    for (std::size_t i = objectIds.size(); i > 0; --i) {
        const uint32_t id = objectIds[i - 1];
        if (scene.Find(id) != nullptr) {
            scene.Remove(id);
        }
    }
    for (std::size_t i = 0; i < sideEffects.size(); ++i) {
        if (!sideEffects[i].beforeJson.empty()) {
            scene.Upsert(Scene::DecodeObjectJson(sideEffects[i].beforeJson));
        }
    }
}

DeleteObjectsCommand::Capture DeleteObjectsCommand::CaptureBeforeDelete(const Scene& scene,
                                                                        const std::vector<uint32_t>& rootIds) {
    Capture cap;
    cap.beforeDayNight = scene.dayNight;

    std::unordered_set<uint32_t> removedSet;
    for (uint32_t rootId : rootIds) {
        if (rootId != 0 && scene.Find(rootId) != nullptr) {
            removedSet.insert(rootId);
        }
    }
    if (removedSet.empty()) {
        return cap;
    }

    bool expanded = true;
    while (expanded) {
        expanded = false;
        for (const GameObject& obj : scene.objects) {
            if (removedSet.count(obj.parent) > 0 && removedSet.insert(obj.id).second) {
                expanded = true;
            }
        }
    }

    cap.removedIds.assign(removedSet.begin(), removedSet.end());
    SortIdsParentFirst(scene, cap.removedIds);
    cap.removedObjectJsons.reserve(cap.removedIds.size());
    for (uint32_t id : cap.removedIds) {
        cap.removedObjectJsons.push_back(Scene::EncodeObjectJson(*scene.Find(id)));
    }

    for (const GameObject& obj : scene.objects) {
        if (removedSet.count(obj.id) == 0 && ObjectReferencesAny(obj, removedSet)) {
            cap.affectedRefHoldersBefore.emplace_back(obj.id, Scene::EncodeObjectJson(obj));
        }
    }

    return cap;
}

std::unique_ptr<DeleteObjectsCommand> DeleteObjectsCommand::FinalizeAfterDelete(
    std::string commandName,
    const Capture& capture,
    const Scene& sceneAfter,
    std::vector<uint32_t> beforeSel,
    std::vector<uint32_t> afterSel) {
    if (capture.removedIds.empty()) {
        return nullptr;
    }

    std::vector<ModifyObjectsCommand::ObjectDelta> refFixes;
    for (const auto& pair : capture.affectedRefHoldersBefore) {
        const GameObject* afterObj = sceneAfter.Find(pair.first);
        if (afterObj != nullptr) {
            const std::string afterJson = Scene::EncodeObjectJson(*afterObj);
            if (afterJson != pair.second) {
                refFixes.push_back({pair.first, pair.second, afterJson});
            }
        }
    }

    std::optional<DayNightCycle> beforeCycle;
    std::optional<DayNightCycle> afterCycle;
    if (!DayNightEquals(capture.beforeDayNight, sceneAfter.dayNight)) {
        beforeCycle = capture.beforeDayNight;
        afterCycle = sceneAfter.dayNight;
    }

    return std::make_unique<DeleteObjectsCommand>(
        std::move(commandName), capture.removedObjectJsons, capture.removedIds, std::move(refFixes),
        beforeCycle, afterCycle, std::move(beforeSel), std::move(afterSel));
}

DeleteObjectsCommand::DeleteObjectsCommand(std::string commandName,
                                           std::vector<std::string> removedObjectJsons,
                                           std::vector<uint32_t> removedObjectIds,
                                           std::vector<ModifyObjectsCommand::ObjectDelta> refFixDeltas,
                                           std::optional<DayNightCycle> beforeCycle,
                                           std::optional<DayNightCycle> afterCycle,
                                           std::vector<uint32_t> beforeSel,
                                           std::vector<uint32_t> afterSel)
    : label(std::move(commandName)),
      removedJsons(std::move(removedObjectJsons)),
      removedIds(std::move(removedObjectIds)),
      refFixes(std::move(refFixDeltas)),
      beforeDayNight(beforeCycle),
      afterDayNight(afterCycle),
      beforeSelection(std::move(beforeSel)),
      afterSelection(std::move(afterSel)) {}

void DeleteObjectsCommand::Execute(Scene& scene) {
    for (std::size_t i = 0; i < removedIds.size(); ++i) {
        if (scene.Find(removedIds[i]) != nullptr) {
            scene.Remove(removedIds[i]);
        }
    }
    for (std::size_t i = 0; i < refFixes.size(); ++i) {
        if (!refFixes[i].afterJson.empty()) {
            scene.Upsert(Scene::DecodeObjectJson(refFixes[i].afterJson));
        }
    }
    if (afterDayNight.has_value()) {
        scene.dayNight = *afterDayNight;
    }
}

void DeleteObjectsCommand::Undo(Scene& scene) {
    std::vector<GameObject> decoded;
    decoded.reserve(removedJsons.size());
    for (std::size_t i = 0; i < removedJsons.size(); ++i) {
        decoded.push_back(Scene::DecodeObjectJson(removedJsons[i]));
    }
    UpsertDecodedParentFirst(scene, decoded);

    for (std::size_t i = 0; i < refFixes.size(); ++i) {
        if (!refFixes[i].beforeJson.empty()) {
            scene.Upsert(Scene::DecodeObjectJson(refFixes[i].beforeJson));
        }
    }
    if (beforeDayNight.has_value()) {
        scene.dayNight = *beforeDayNight;
    }
}

ReparentObjectsCommand::ReparentObjectsCommand(std::string commandName, std::vector<Entry> entries)
    : label(std::move(commandName)), items(std::move(entries)) {}

void ReparentObjectsCommand::Execute(Scene& scene) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        GameObject* object = scene.Find(items[i].objectId);
        if (object != nullptr) {
            object->parent = items[i].afterParent;
            object->transform = items[i].afterTransform;
            scene.MarkTransformDirty(object->id);
        }
    }
}

void ReparentObjectsCommand::Undo(Scene& scene) {
    for (std::size_t i = items.size(); i > 0; --i) {
        const Entry& entry = items[i - 1];
        GameObject* object = scene.Find(entry.objectId);
        if (object != nullptr) {
            object->parent = entry.beforeParent;
            object->transform = entry.beforeTransform;
            scene.MarkTransformDirty(object->id);
        }
    }
}

ModifySceneSettingsCommand::ModifySceneSettingsCommand(std::string commandName,
                                                       std::optional<SceneLighting> beforeLight,
                                                       std::optional<SceneLighting> afterLight,
                                                       std::optional<SceneView> beforeViewState,
                                                       std::optional<SceneView> afterViewState,
                                                       uint64_t mergeKey)
    : label(std::move(commandName)),
      beforeLighting(beforeLight),
      afterLighting(afterLight),
      beforeView(beforeViewState),
      afterView(afterViewState),
      mergeId(mergeKey) {}

void ModifySceneSettingsCommand::Execute(Scene& scene) {
    if (afterLighting.has_value()) {
        scene.lighting = *afterLighting;
    }
    if (afterView.has_value()) {
        scene.view = *afterView;
    }
}

void ModifySceneSettingsCommand::Undo(Scene& scene) {
    if (beforeLighting.has_value()) {
        scene.lighting = *beforeLighting;
    }
    if (beforeView.has_value()) {
        scene.view = *beforeView;
    }
}

bool ModifySceneSettingsCommand::MergeWith(const IEditCommand& newer) {
    if (mergeId == 0 || newer.MergeKey() != mergeId) {
        return false;
    }
    const ModifySceneSettingsCommand* other = dynamic_cast<const ModifySceneSettingsCommand*>(&newer);
    if (other == nullptr) {
        return false;
    }
    if (beforeLighting.has_value() != other->beforeLighting.has_value() ||
        beforeView.has_value() != other->beforeView.has_value()) {
        return false;
    }
    if (afterLighting.has_value()) {
        afterLighting = other->afterLighting;
    }
    if (afterView.has_value()) {
        afterView = other->afterView;
    }
    return true;
}

std::unique_ptr<SceneDiffCommand> SceneDiffCommand::CreateFromDiff(
    std::string commandName,
    const Scene& beforeState,
    const Scene& afterState,
    std::vector<uint32_t> beforeSel,
    std::vector<uint32_t> afterSel) {
    auto cmd = std::unique_ptr<SceneDiffCommand>(new SceneDiffCommand());
    cmd->label = std::move(commandName);
    cmd->beforeSelection = std::move(beforeSel);
    cmd->afterSelection = std::move(afterSel);

    std::unordered_map<uint32_t, const GameObject*> beforeMap;
    beforeMap.reserve(beforeState.objects.size());
    for (const GameObject& obj : beforeState.objects) {
        beforeMap[obj.id] = &obj;
    }

    std::unordered_map<uint32_t, const GameObject*> afterMap;
    afterMap.reserve(afterState.objects.size());
    for (const GameObject& obj : afterState.objects) {
        afterMap[obj.id] = &obj;
    }

    for (const GameObject& afterObj : afterState.objects) {
        const auto it = beforeMap.find(afterObj.id);
        if (it == beforeMap.end()) {
            cmd->addedIds.push_back(afterObj.id);
        } else {
            const std::string beforeJson = Scene::EncodeObjectJson(*it->second);
            const std::string afterJson = Scene::EncodeObjectJson(afterObj);
            if (beforeJson != afterJson) {
                cmd->modifiedObjects.push_back({afterObj.id, beforeJson, afterJson});
            }
        }
    }

    for (const GameObject& beforeObj : beforeState.objects) {
        if (afterMap.find(beforeObj.id) == afterMap.end()) {
            cmd->removedIds.push_back(beforeObj.id);
        }
    }

    SortIdsParentFirst(afterState, cmd->addedIds);
    cmd->addedJsons.reserve(cmd->addedIds.size());
    for (uint32_t id : cmd->addedIds) {
        cmd->addedJsons.push_back(Scene::EncodeObjectJson(*afterMap[id]));
    }

    SortIdsParentFirst(beforeState, cmd->removedIds);
    cmd->removedJsons.reserve(cmd->removedIds.size());
    for (uint32_t id : cmd->removedIds) {
        cmd->removedJsons.push_back(Scene::EncodeObjectJson(*beforeMap[id]));
    }

    if (!LightingEquals(beforeState.lighting, afterState.lighting)) {
        cmd->beforeLighting = beforeState.lighting;
        cmd->afterLighting = afterState.lighting;
    }
    if (!DayNightEquals(beforeState.dayNight, afterState.dayNight)) {
        cmd->beforeDayNight = beforeState.dayNight;
        cmd->afterDayNight = afterState.dayNight;
    }
    if (!SceneViewEquals(beforeState.view, afterState.view)) {
        cmd->beforeView = beforeState.view;
        cmd->afterView = afterState.view;
    }

    const bool hasAnyChange = !cmd->addedIds.empty() || !cmd->removedIds.empty() || !cmd->modifiedObjects.empty() ||
                              cmd->beforeLighting.has_value() || cmd->beforeDayNight.has_value() ||
                              cmd->beforeView.has_value();
    if (!hasAnyChange) {
        return nullptr;
    }
    return cmd;
}

void SceneDiffCommand::Execute(Scene& scene) {
    std::vector<GameObject> toUpsert;
    toUpsert.reserve(addedJsons.size() + modifiedObjects.size());
    for (std::size_t i = 0; i < addedJsons.size(); ++i) {
        toUpsert.push_back(Scene::DecodeObjectJson(addedJsons[i]));
    }
    for (std::size_t i = 0; i < modifiedObjects.size(); ++i) {
        if (!modifiedObjects[i].afterJson.empty()) {
            toUpsert.push_back(Scene::DecodeObjectJson(modifiedObjects[i].afterJson));
        }
    }
    UpsertDecodedParentFirst(scene, toUpsert);

    for (std::size_t i = removedIds.size(); i > 0; --i) {
        const uint32_t id = removedIds[i - 1];
        if (scene.Find(id) != nullptr) {
            scene.Remove(id);
        }
    }

    if (afterLighting.has_value()) {
        scene.lighting = *afterLighting;
    }
    if (afterDayNight.has_value()) {
        scene.dayNight = *afterDayNight;
    }
    if (afterView.has_value()) {
        scene.view = *afterView;
    }
}

void SceneDiffCommand::Undo(Scene& scene) {
    std::vector<GameObject> toUpsert;
    toUpsert.reserve(removedJsons.size() + modifiedObjects.size());
    for (std::size_t i = 0; i < removedJsons.size(); ++i) {
        toUpsert.push_back(Scene::DecodeObjectJson(removedJsons[i]));
    }
    for (std::size_t i = 0; i < modifiedObjects.size(); ++i) {
        if (!modifiedObjects[i].beforeJson.empty()) {
            toUpsert.push_back(Scene::DecodeObjectJson(modifiedObjects[i].beforeJson));
        }
    }
    UpsertDecodedParentFirst(scene, toUpsert);

    for (std::size_t i = addedIds.size(); i > 0; --i) {
        const uint32_t id = addedIds[i - 1];
        if (scene.Find(id) != nullptr) {
            scene.Remove(id);
        }
    }

    if (beforeLighting.has_value()) {
        scene.lighting = *beforeLighting;
    }
    if (beforeDayNight.has_value()) {
        scene.dayNight = *beforeDayNight;
    }
    if (beforeView.has_value()) {
        scene.view = *beforeView;
    }
}

ModifyCsgGroupCommand::ModifyCsgGroupCommand(uint32_t groupId,
                                             CsgGroupComponent beforeGroup,
                                             CsgGroupComponent afterGroup,
                                             std::string commandName)
    : groupObjectId(groupId),
      before(std::move(beforeGroup)),
      after(std::move(afterGroup)),
      label(std::move(commandName)) {}

void ModifyCsgGroupCommand::Execute(Scene& scene) {
    if (GameObject* object = scene.Find(groupObjectId)) {
        object->csgGroup = after;
    }
}

void ModifyCsgGroupCommand::Undo(Scene& scene) {
    if (GameObject* object = scene.Find(groupObjectId)) {
        object->csgGroup = before;
    }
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

std::unique_ptr<IEditCommand> CommandHistory::PopUndo() {
    if (undoStack.empty()) {
        return nullptr;
    }
    std::unique_ptr<IEditCommand> cmd = std::move(undoStack.back());
    undoStack.pop_back();
    mergeBlocked = true;
    return cmd;
}

std::unique_ptr<IEditCommand> CommandHistory::PopRedo() {
    if (redoStack.empty()) {
        return nullptr;
    }
    std::unique_ptr<IEditCommand> cmd = std::move(redoStack.back());
    redoStack.pop_back();
    mergeBlocked = true;
    return cmd;
}

void CommandHistory::PushRedo(std::unique_ptr<IEditCommand> command) {
    if (!command) {
        return;
    }
    redoStack.push_back(std::move(command));
    mergeBlocked = true;
}

void CommandHistory::PushUndoDirect(std::unique_ptr<IEditCommand> command) {
    if (!command) {
        return;
    }
    undoStack.push_back(std::move(command));
    TrimToLimit();
    mergeBlocked = true;
}

void CommandHistory::RebaseCsgUndoVersion(uint32_t groupId, uint64_t expectedOldVersion, uint64_t newVersion) {
    for (auto it = undoStack.rbegin(); it != undoStack.rend(); ++it) {
        if (auto* csg = dynamic_cast<ModifyCsgGroupCommand*>(it->get())) {
            if (csg->GroupId() == groupId) {
                if (csg->AfterGroup().version == expectedOldVersion) {
                    csg->SetAfterVersion(newVersion);
                }
                break;
            }
        }
    }
}

void CommandHistory::RebaseCsgRedoVersion(uint32_t groupId, uint64_t expectedOldVersion, uint64_t newVersion) {
    for (auto it = redoStack.rbegin(); it != redoStack.rend(); ++it) {
        if (auto* csg = dynamic_cast<ModifyCsgGroupCommand*>(it->get())) {
            if (csg->GroupId() == groupId) {
                if (csg->BeforeGroup().version == expectedOldVersion) {
                    csg->SetBeforeVersion(newVersion);
                }
                break;
            }
        }
    }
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
