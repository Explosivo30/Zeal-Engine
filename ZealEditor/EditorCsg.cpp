#include "Editor.h"
#include "EditCommand.h"
#include "../EngineRuntimeZeal/Csg.h"
#include "../EngineRuntimeZeal/ZealConstants.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

uint32_t Editor::CreateNewCsgGroup() {
    if (scene.objects.size() >= ZealConstants::Scene::MaxObjects) {
        Log("Object limit reached.");
        return 0;
    }

    int existingCsgCount = 0;
    for (const GameObject& obj : scene.objects) {
        if (obj.csgGroup.has_value()) {
            ++existingCsgCount;
        }
    }

    const std::vector<uint32_t> beforeSel = ActiveSelection();
    GameObject group;
    group.name = (existingCsgCount == 0)
                     ? std::string("CSG Group")
                     : ("CSG Group " + std::to_string(existingCsgCount + 1));
    group.csgGroup = CsgGroupComponent{};
    group.collider = ColliderComponent{};
    group.collider->type = ColliderType::Mesh;
    group.collider->useMeshBounds = false;
    const uint32_t newId = scene.Add(std::move(group));
    csgState.activeGroupId = newId;
    csgState.selectedBrushId = 0;
    csgState.selectedFaceIndex = -1;
    selection.SelectSingle(newId);
    RebuildCsgGroup(newId);
    PushExecutedCommand(CreateObjectsCommand::FromSceneObjects(
        "Create CSG Group", scene, {newId}, {}, beforeSel, ActiveSelection()));
    SendObjectToCollab(newId);
    return newId;
}

uint32_t Editor::EnsureActiveCsgGroup() {
    if (csgState.activeGroupId != 0) {
        if (const GameObject* activeObj = scene.Find(csgState.activeGroupId);
            activeObj != nullptr && activeObj->csgGroup.has_value()) {
            return activeObj->id;
        }
        csgState.activeGroupId = 0;
    }

    if (const uint32_t selectedId = selection.Active(); selectedId != 0) {
        if (const GameObject* selObj = scene.Find(selectedId);
            selObj != nullptr && selObj->csgGroup.has_value()) {
            csgState.activeGroupId = selObj->id;
            return selObj->id;
        }
    }

    for (const GameObject& obj : scene.objects) {
        if (obj.csgGroup.has_value() && !IsCsgGroupLockedByOther(obj.id)) {
            csgState.activeGroupId = obj.id;
            return obj.id;
        }
    }

    return CreateNewCsgGroup();
}

bool Editor::IsCsgGroupLockedByOther(uint32_t groupId) const {
    if (groupId == 0 || !IsInCollabSession())
        return false;
    const auto locks = collabServer.IsRunning() ? collabServer.CsgGroupLocks() : collab.CsgGroupLocks();
    const auto it = locks.find(groupId);
    if (it == locks.end() || it->second == 0)
        return false;
    return it->second != CollabLocalPeerId();
}

std::string Editor::CsgGroupLockOwnerName(uint32_t groupId) const {
    if (groupId == 0 || !IsInCollabSession())
        return {};
    const auto locks = collabServer.IsRunning() ? collabServer.CsgGroupLocks() : collab.CsgGroupLocks();
    const auto it = locks.find(groupId);
    if (it == locks.end() || it->second == 0)
        return {};
    const uint32_t ownerId = it->second;
    for (const CollabPeerInfo& p : CollabPeers()) {
        if (p.id == ownerId)
            return p.name;
    }
    return "Peer #" + std::to_string(ownerId);
}

bool Editor::BeginCsgGroupEditLease(uint32_t groupId) {
    if (groupId == 0)
        return false;
    if (csgState.activeLeaseGroupId != 0 && csgState.activeLeaseGroupId != groupId) {
        EndCsgGroupEditLease(csgState.activeLeaseGroupId);
    }

    if (!IsInCollabSession()) {
        csgState.activeLeaseGroupId = groupId;
        csgState.leasePending = false;
        csgState.leaseDeniedNotice.clear();
        return true;
    }

    if (collabServer.IsRunning()) {
        const CollabServer::CsgLockResult res = collabServer.TryAcquireCsgGroupLock(0, groupId);
        if (!res.granted) {
            const std::string owner = !res.ownerName.empty() ? res.ownerName : CsgGroupLockOwnerName(groupId);
            csgState.leaseDeniedNotice = !res.reason.empty()
                ? res.reason
                : ("Grupo CSG bloqueado por " + (owner.empty() ? std::string("otro usuario") : owner));
            Notify(csgState.leaseDeniedNotice, ToastKind::Warning, 4.0f);
            Log("CSG lease denied: " + csgState.leaseDeniedNotice);
            return false;
        }
        csgState.activeLeaseGroupId = groupId;
        csgState.leasePending = false;
        csgState.leaseDeniedNotice.clear();
        return true;
    }

    if (collab.IsConnected()) {
        if (IsCsgGroupLockedByOther(groupId)) {
            const std::string owner = CsgGroupLockOwnerName(groupId);
            csgState.leaseDeniedNotice =
                "Grupo CSG bloqueado por " + (owner.empty() ? std::string("otro usuario") : owner);
            Notify(csgState.leaseDeniedNotice, ToastKind::Warning, 4.0f);
            Log("CSG lease denied: " + csgState.leaseDeniedNotice);
            return false;
        }
        csgState.activeLeaseGroupId = groupId;
        csgState.leasePending = true;
        csgState.leaseDeniedNotice.clear();
        collab.SendCsgGroupLockRequest(groupId, false);
        return true;
    }

    return false;
}

void Editor::EndCsgGroupEditLease(uint32_t groupId) {
    const uint32_t targetId = (groupId != 0) ? groupId : csgState.activeLeaseGroupId;
    if (targetId != 0) {
        if (collabServer.IsRunning()) {
            collabServer.ReleaseCsgGroupLock(0, targetId);
        } else if (collab.IsConnected()) {
            collab.SendCsgGroupLockRequest(targetId, true);
        }
    }
    if (groupId == 0 || groupId == csgState.activeLeaseGroupId) {
        csgState.activeLeaseGroupId = 0;
        csgState.leasePending = false;
    }
}

bool Editor::CommitCsgGroupChange(uint32_t groupId,
                                  const CsgGroupComponent& beforeGroup,
                                  const CsgGroupComponent& afterGroup,
                                  const std::string& label,
                                  bool releaseLeaseAfter) {
    GameObject* obj = scene.Find(groupId);
    if (!obj || !obj->csgGroup.has_value())
        return false;

    CsgGroupComponent beforeCopy = beforeGroup;
    CsgGroupComponent afterCopy = afterGroup;
    const uint64_t expectedVersion = beforeCopy.version;

    if (!IsInCollabSession()) {
        afterCopy.version = std::max(afterCopy.version, expectedVersion + 1);
        obj->csgGroup = afterCopy;
        RebuildCsgGroup(groupId);
        PushExecutedCommand(std::make_unique<ModifyCsgGroupCommand>(groupId, beforeCopy, afterCopy, label));
        if (releaseLeaseAfter) {
            EndCsgGroupEditLease(groupId);
        }
        dirty = true;
        return true;
    }

    if (collabServer.IsRunning()) {
        GameObject proposed = *obj;
        proposed.csgGroup = afterCopy;
        const uint64_t reqId = nextCsgRequestId++;
        const CollabServer::CsgCommitResult res = collabServer.TryCommitCsgGroup(
            scene, 0, proposed, expectedVersion, "edit", releaseLeaseAfter, reqId);
        if (!res.accepted) {
            if (res.authoritativeObject.has_value()) {
                scene.Upsert(*res.authoritativeObject);
            } else if (GameObject* cur = scene.Find(groupId)) {
                cur->csgGroup = beforeCopy;
            }
            RebuildCsgGroup(groupId);
            const std::string reason = !res.reason.empty() ? res.reason : "Conflicto de version o bloqueo CSG.";
            csgState.leaseDeniedNotice = reason;
            Notify(reason, ToastKind::Warning, 4.0f);
            Log("CSG commit rejected: " + reason);
            if (releaseLeaseAfter) {
                EndCsgGroupEditLease(groupId);
            }
            return false;
        }
        afterCopy.version = res.version;
        RebuildCsgGroup(groupId);
        PushExecutedCommand(std::make_unique<ModifyCsgGroupCommand>(groupId, beforeCopy, afterCopy, label));
        if (releaseLeaseAfter && csgState.activeLeaseGroupId == groupId) {
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
        }
        dirty = true;
        return true;
    }

    if (collab.IsConnected()) {
        if (IsCsgGroupLockedByOther(groupId)) {
            obj->csgGroup = beforeCopy;
            RebuildCsgGroup(groupId);
            const std::string owner = CsgGroupLockOwnerName(groupId);
            csgState.leaseDeniedNotice =
                "Grupo CSG bloqueado por " + (owner.empty() ? std::string("otro usuario") : owner);
            Notify(csgState.leaseDeniedNotice, ToastKind::Warning, 4.0f);
            Log("CSG commit rejected: " + csgState.leaseDeniedNotice);
            return false;
        }
        afterCopy.version = expectedVersion + 1;
        obj->csgGroup = afterCopy;
        RebuildCsgGroup(groupId);
        PushExecutedCommand(std::make_unique<ModifyCsgGroupCommand>(groupId, beforeCopy, afterCopy, label));
        const uint64_t reqId = nextCsgRequestId++;
        collab.SendCsgGroupCommit(*obj, expectedVersion, "edit", releaseLeaseAfter, reqId);
        if (releaseLeaseAfter && csgState.activeLeaseGroupId == groupId) {
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
        }
        dirty = true;
        return true;
    }

    return false;
}

void Editor::RebuildCsgGroup(uint32_t groupId) {
    pendingCsgRebuilds.erase(groupId);
    GameObject* obj = scene.Find(groupId);
    if (!obj || !obj->csgGroup.has_value()) {
        csgBuilds.erase(groupId);
        return;
    }
    csgBuilds[groupId] = RebuildCsgGroupMesh(*obj, assets);
}

void Editor::ScheduleCsgRebuild(uint32_t groupId) {
    if (groupId == 0)
        return;
    pendingCsgRebuilds[groupId] = glfwGetTime() + 0.06;
}

const CsgBuildResult* Editor::GetCsgBuild(uint32_t groupId) const {
    const auto it = csgBuilds.find(groupId);
    return (it != csgBuilds.end()) ? &it->second : nullptr;
}

void Editor::PumpScheduledCsgRebuilds(double nowSeconds) {
    if (!csgState.autoRebuild || pendingCsgRebuilds.empty())
        return;
    std::vector<uint32_t> ready;
    for (const auto& kv : pendingCsgRebuilds) {
        if (nowSeconds >= kv.second) {
            ready.push_back(kv.first);
        }
    }
    for (uint32_t groupId : ready) {
        RebuildCsgGroup(groupId);
    }
}

void Editor::RebuildAllCsgBuilds() {
    pendingCsgRebuilds.clear();
    csgBuilds.clear();
    for (GameObject& obj : scene.objects) {
        if (obj.csgGroup.has_value()) {
            csgBuilds[obj.id] = RebuildCsgGroupMesh(obj, assets);
        }
    }
}

bool Editor::TryUndoCsgCommand() {
    auto* csgCmd = dynamic_cast<ModifyCsgGroupCommand*>(history.PeekUndo());
    if (!csgCmd) {
        return false;
    }

    const uint32_t groupId = csgCmd->GroupId();
    GameObject* obj = scene.Find(groupId);
    if (!obj || !obj->csgGroup.has_value()) {
        history.PopUndo();
        return true;
    }
    const uint64_t expectedVersion = csgCmd->AfterGroup().version;
    if (!IsInCollabSession()) {
        auto cmd = history.PopUndo();
        cmd->Undo(scene);
        history.PushRedo(std::move(cmd));
        RebuildCsgGroup(groupId);
        dirty = true;
        loadCancelled = false;
        return true;
    }
    if (collabServer.IsRunning()) {
        GameObject proposed = *obj;
        proposed.csgGroup = csgCmd->BeforeGroup();
        const uint64_t reqId = nextCsgRequestId++;
        const CollabServer::CsgCommitResult res = collabServer.TryCommitCsgGroup(
            scene, 0, proposed, expectedVersion, "undo", true, reqId);
        if (res.accepted) {
            auto cmd = history.PopUndo();
            auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
            const uint64_t oldBeforeVer = typed->BeforeGroup().version;
            typed->SetBeforeVersion(res.version);
            history.RebaseCsgUndoVersion(groupId, oldBeforeVer, res.version);
            history.PushRedo(std::move(cmd));
            RebuildCsgGroup(groupId);
            if (csgState.activeLeaseGroupId == groupId) {
                csgState.activeLeaseGroupId = 0;
                csgState.leasePending = false;
            }
            dirty = true;
            loadCancelled = false;
            return true;
        }
        const std::string reason = !res.reason.empty() ? res.reason : "Conflicto de version o bloqueo";
        const std::string msg = "No se puede deshacer en '" + obj->name + "': " + reason;
        Notify(msg, ToastKind::Warning, 4.5f);
        Log(msg);
        history.PopUndo();
        return true;
    }
    if (collab.IsConnected()) {
        if (IsCsgGroupLockedByOther(groupId)) {
            const std::string owner = CsgGroupLockOwnerName(groupId);
            const std::string msg = "No se puede deshacer en '" + obj->name + "': bloqueado por " +
                                    (owner.empty() ? std::string("otro usuario") : owner);
            Notify(msg, ToastKind::Warning, 4.5f);
            Log(msg);
            history.PopUndo();
            return true;
        }
        if (obj->csgGroup->version != expectedVersion) {
            const std::string msg = "No se puede deshacer en '" + obj->name +
                                    "': otro usuario modifico este grupo.";
            Notify(msg, ToastKind::Warning, 4.5f);
            Log(msg);
            history.PopUndo();
            return true;
        }
        auto cmd = history.PopUndo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        const uint64_t oldBeforeVer = typed->BeforeGroup().version;
        CsgGroupComponent target = typed->BeforeGroup();
        target.version = expectedVersion + 1;
        typed->SetBeforeVersion(target.version);
        history.RebaseCsgUndoVersion(groupId, oldBeforeVer, target.version);
        obj->csgGroup = target;
        history.PushRedo(std::move(cmd));
        RebuildCsgGroup(groupId);
        const uint64_t reqId = nextCsgRequestId++;
        collab.SendCsgGroupCommit(*obj, expectedVersion, "undo", true, reqId);
        if (csgState.activeLeaseGroupId == groupId) {
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
        }
        dirty = true;
        loadCancelled = false;
        return true;
    }

    return false;
}

bool Editor::TryRedoCsgCommand() {
    auto* csgCmd = dynamic_cast<ModifyCsgGroupCommand*>(history.PeekRedo());
    if (!csgCmd) {
        return false;
    }

    const uint32_t groupId = csgCmd->GroupId();
    GameObject* obj = scene.Find(groupId);
    if (!obj || !obj->csgGroup.has_value()) {
        history.PopRedo();
        return true;
    }
    const uint64_t expectedVersion = csgCmd->BeforeGroup().version;
    if (!IsInCollabSession()) {
        auto cmd = history.PopRedo();
        cmd->Execute(scene);
        history.PushUndoDirect(std::move(cmd));
        RebuildCsgGroup(groupId);
        dirty = true;
        loadCancelled = false;
        return true;
    }
    if (collabServer.IsRunning()) {
        GameObject proposed = *obj;
        proposed.csgGroup = csgCmd->AfterGroup();
        const uint64_t reqId = nextCsgRequestId++;
        const CollabServer::CsgCommitResult res = collabServer.TryCommitCsgGroup(
            scene, 0, proposed, expectedVersion, "redo", true, reqId);
        if (res.accepted) {
            auto cmd = history.PopRedo();
            auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
            const uint64_t oldAfterVer = typed->AfterGroup().version;
            typed->SetAfterVersion(res.version);
            history.RebaseCsgRedoVersion(groupId, oldAfterVer, res.version);
            history.PushUndoDirect(std::move(cmd));
            RebuildCsgGroup(groupId);
            if (csgState.activeLeaseGroupId == groupId) {
                csgState.activeLeaseGroupId = 0;
                csgState.leasePending = false;
            }
            dirty = true;
            loadCancelled = false;
            return true;
        }
        const std::string reason = !res.reason.empty() ? res.reason : "Conflicto de version o bloqueo";
        const std::string msg = "No se puede rehacer en '" + obj->name + "': " + reason;
        Notify(msg, ToastKind::Warning, 4.5f);
        Log(msg);
        history.PopRedo();
        return true;
    }
    if (collab.IsConnected()) {
        if (IsCsgGroupLockedByOther(groupId)) {
            const std::string owner = CsgGroupLockOwnerName(groupId);
            const std::string msg = "No se puede rehacer en '" + obj->name + "': bloqueado por " +
                                    (owner.empty() ? std::string("otro usuario") : owner);
            Notify(msg, ToastKind::Warning, 4.5f);
            Log(msg);
            history.PopRedo();
            return true;
        }
        if (obj->csgGroup->version != expectedVersion) {
            const std::string msg = "No se puede rehacer en '" + obj->name +
                                    "': otro usuario modifico este grupo.";
            Notify(msg, ToastKind::Warning, 4.5f);
            Log(msg);
            history.PopRedo();
            return true;
        }
        auto cmd = history.PopRedo();
        auto* typed = static_cast<ModifyCsgGroupCommand*>(cmd.get());
        const uint64_t oldAfterVer = typed->AfterGroup().version;
        CsgGroupComponent target = typed->AfterGroup();
        target.version = expectedVersion + 1;
        typed->SetAfterVersion(target.version);
        history.RebaseCsgRedoVersion(groupId, oldAfterVer, target.version);
        obj->csgGroup = target;
        history.PushUndoDirect(std::move(cmd));
        RebuildCsgGroup(groupId);
        const uint64_t reqId = nextCsgRequestId++;
        collab.SendCsgGroupCommit(*obj, expectedVersion, "redo", true, reqId);
        if (csgState.activeLeaseGroupId == groupId) {
            csgState.activeLeaseGroupId = 0;
            csgState.leasePending = false;
        }
        dirty = true;
        loadCancelled = false;
        return true;
    }

    return false;
}
