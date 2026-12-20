#include "PrefabSystem.h"

#include "Assets.h"
#include "Platform.h"
#include "PrefabSerialization.h"
#include "Scene.h"

#include <json.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace {

using Json = nlohmann::json;

bool IsIgnoredDiffKey(const std::string& key) {
    return key == "id" || key == "parent" || key == "prefab";
}

bool JsonNearlyEqual(const Json& a, const Json& b) {
    if (a.type() != b.type()) {
        if (a.is_number() && b.is_number()) {
            return std::abs(a.get<double>() - b.get<double>()) < 1e-4;
        }
        return false;
    }
    if (a.is_number()) {
        return std::abs(a.get<double>() - b.get<double>()) < 1e-4;
    }
    if (a.is_array()) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (!JsonNearlyEqual(a[i], b[i])) return false;
        }
        return true;
    }
    if (a.is_object()) {
        if (a.size() != b.size()) return false;
        for (const auto& item : a.items()) {
            if (!b.contains(item.key()) || !JsonNearlyEqual(item.value(), b.at(item.key()))) {
                return false;
            }
        }
        return true;
    }
    return a == b;
}

// Normalizes root transform comparison so moving a prefab instance in the world is not treated as an override
Json NormalizedFieldForDiff(const Json& objJson, const std::string& key, bool isInstanceRoot) {
    if (!objJson.contains(key)) {
        return Json{};
    }
    Json value = objJson.at(key);
    if (isInstanceRoot && key == "transform" && value.is_object()) {
        value.erase("position");
    }
    return value;
}

std::string CanonicalPrefabToken(const AssetManager& assets, const std::string& keyOrGuid) {
    const std::string resolvedKey = assets.ResolveKey(keyOrGuid);
    const std::string guid = assets.GuidFor(resolvedKey);
    return !guid.empty() ? guid : (!resolvedKey.empty() ? resolvedKey : keyOrGuid);
}

std::filesystem::path ResolvePrefabPath(const AssetManager& assets, const std::string& keyOrGuid) {
    const std::string resolvedKey = assets.ResolveKey(keyOrGuid);
    if (resolvedKey.empty()) {
        return {};
    }
    const std::filesystem::path p = assets.Path(resolvedKey);
    std::error_code ec;
    if (std::filesystem::is_regular_file(p, ec)) {
        return p;
    }
    return {};
}

std::vector<std::uint32_t> CollectSubtreeOrder(const Scene& scene, std::uint32_t rootId) {
    std::vector<std::uint32_t> order;
    if (!scene.Find(rootId)) {
        return order;
    }
    std::unordered_set<std::uint32_t> seen;
    order.push_back(rootId);
    seen.insert(rootId);
    for (std::size_t i = 0; i < order.size(); ++i) {
        const std::uint32_t cur = order[i];
        for (const GameObject& obj : scene.objects) {
            if (obj.parent == cur && seen.insert(obj.id).second) {
                order.push_back(obj.id);
            }
        }
    }
    return order;
}

std::vector<std::uint32_t> CollectOwnedNodes(const Scene& scene, std::uint32_t instanceRootId) {
    std::vector<std::uint32_t> owned;
    const std::vector<std::uint32_t> subtree = CollectSubtreeOrder(scene, instanceRootId);
    for (std::uint32_t id : subtree) {
        const GameObject* obj = scene.Find(id);
        if (!obj || !obj->prefab) continue;
        if (obj->prefab->instanceRootId == instanceRootId || obj->prefab->outerInstanceRootId == instanceRootId) {
            owned.push_back(id);
        }
    }
    return owned;
}

std::uint32_t SourceIdForOwner(const PrefabInstanceData& link, std::uint32_t ownerRootId) {
    if (link.instanceRootId == ownerRootId) {
        return link.sourceObjectId;
    }
    if (link.outerInstanceRootId == ownerRootId) {
        return link.outerSourceObjectId;
    }
    return 0;
}

void ApplyOverridesMapToObject(GameObject& obj, const std::map<std::string, std::string>& overrides, bool preserveRootPos) {
    if (overrides.empty()) {
        return;
    }
    const std::uint32_t savedId = obj.id;
    const std::uint32_t savedParent = obj.parent;
    const glm::vec3 savedPos = obj.transform.position;
    const std::optional<PrefabInstanceData> savedLink = obj.prefab;

    Json liveJson = Json::parse(Scene::EncodeObjectJson(obj));
    for (const auto& [fieldKey, rawVal] : overrides) {
        if (IsIgnoredDiffKey(fieldKey)) continue;
        try {
            const Json parsed = Json::parse(rawVal);
            if (parsed.is_null()) {
                liveJson.erase(fieldKey);
            } else if (preserveRootPos && fieldKey == "transform" && parsed.is_object() && liveJson.contains("transform")) {
                Json merged = parsed;
                merged["position"] = liveJson["transform"]["position"];
                liveJson["transform"] = merged;
            } else {
                liveJson[fieldKey] = parsed;
            }
        } catch (...) {
        }
    }

    GameObject decoded = Scene::DecodeObjectJson(liveJson.dump());
    decoded.id = savedId;
    decoded.parent = savedParent;
    if (preserveRootPos) {
        decoded.transform.position = savedPos;
    }
    decoded.prefab = savedLink;
    obj = std::move(decoded);
}

void RemapInternalScriptRefs(GameObject& obj, const std::unordered_map<std::uint32_t, std::uint32_t>& idRemap) {
    for (auto& [scriptName, fields] : obj.scriptObjects) {
        (void)scriptName;
        for (auto& [fieldKey, targetId] : fields) {
            (void)fieldKey;
            const auto it = idRemap.find(targetId);
            targetId = (it != idRemap.end()) ? it->second : 0u;
        }
    }
    for (auto& [scriptName, fields] : obj.scriptFields) {
        (void)scriptName;
        for (auto& [fieldKey, value] : fields) {
            (void)fieldKey;
            if (std::holds_alternative<GameObjectReference>(value)) {
                GameObjectReference& ref = std::get<GameObjectReference>(value);
                const auto it = idRemap.find(ref.id);
                ref.id = (it != idRemap.end()) ? it->second : 0u;
            }
        }
    }
}

void WritePrefabFileFromSubtree(const Scene& scene,
                                std::uint32_t rootId,
                                const std::string& selfGuid,
                                const std::filesystem::path& path,
                                std::unordered_map<std::uint32_t, std::uint32_t>& outSceneToSourceId) {
    const std::vector<std::uint32_t> order = CollectSubtreeOrder(scene, rootId);
    if (order.empty()) {
        throw std::runtime_error("Prefab root not found.");
    }

    // Reuse existing sourceObjectIds so sibling instances keep matching node IDs after Apply
    std::unordered_set<std::uint32_t> usedSourceIds;
    std::uint32_t maxSourceId = 0;
    for (std::uint32_t id : order) {
        const GameObject* obj = scene.Find(id);
        if (!obj || !obj->prefab) continue;
        const std::uint32_t srcId = SourceIdForOwner(*obj->prefab, rootId);
        if (srcId != 0 && usedSourceIds.insert(srcId).second) {
            outSceneToSourceId[id] = srcId;
            maxSourceId = std::max(maxSourceId, srcId);
        }
    }

    for (std::uint32_t id : order) {
        if (outSceneToSourceId.count(id) == 0) {
            const std::uint32_t assigned = ++maxSourceId;
            usedSourceIds.insert(assigned);
            outSceneToSourceId[id] = assigned;
        }
    }

    std::unordered_set<std::uint32_t> subtreeSet(order.begin(), order.end());
    Json list = Json::array();

    for (std::uint32_t id : order) {
        GameObject copy = *scene.Find(id);
        const std::uint32_t mappedId = outSceneToSourceId.at(id);
        copy.id = mappedId;
        if (id == rootId) {
            copy.parent = 0;
        } else if (outSceneToSourceId.count(copy.parent) > 0) {
            copy.parent = outSceneToSourceId.at(copy.parent);
        }

        // Preserve inner nested prefab links inside the saved asset, stripping self-ownership
        if (copy.prefab) {
            const bool isNestedNode = !copy.prefab->prefabGuid.empty() &&
                                      copy.prefab->prefabGuid != selfGuid &&
                                      copy.prefab->instanceRootId != rootId;
            if (isNestedNode) {
                if (outSceneToSourceId.count(copy.prefab->instanceRootId) > 0) {
                    copy.prefab->instanceRootId = outSceneToSourceId.at(copy.prefab->instanceRootId);
                }
                copy.prefab->outerPrefabGuid.clear();
                copy.prefab->outerSourceObjectId = 0;
                copy.prefab->outerInstanceRootId = 0;
            } else {
                copy.prefab.reset();
            }
        }

        // Remap internal script object references to saved prefab node IDs and drop external refs
        for (auto it = copy.scriptObjects.begin(); it != copy.scriptObjects.end();) {
            for (auto fit = it->second.begin(); fit != it->second.end();) {
                if (subtreeSet.count(fit->second) == 0) {
                    fit = it->second.erase(fit);
                } else {
                    fit->second = outSceneToSourceId.at(fit->second);
                    ++fit;
                }
            }
            if (it->second.empty()) it = copy.scriptObjects.erase(it);
            else ++it;
        }
        for (auto it = copy.scriptFields.begin(); it != copy.scriptFields.end();) {
            for (auto fit = it->second.begin(); fit != it->second.end();) {
                if (std::holds_alternative<GameObjectReference>(fit->second)) {
                    GameObjectReference& ref = std::get<GameObjectReference>(fit->second);
                    if (subtreeSet.count(ref.id) == 0) {
                        fit = it->second.erase(fit);
                        continue;
                    }
                    ref.id = outSceneToSourceId.at(ref.id);
                }
                ++fit;
            }
            if (it->second.empty()) it = copy.scriptFields.erase(it);
            else ++it;
        }

        list.push_back(Json::parse(Scene::EncodeObjectJson(copy)));
    }

    const Json doc = {
        {"format", "zeal-prefab"},
        {"version", 2},
        {"objects", list}
    };
    Zeal::Platform::WriteFileAtomic(path, doc.dump(2));
}

std::uint32_t InstantiateLinkedInternal(Scene& scene,
                                        const AssetManager& assets,
                                        const std::string& prefabKeyOrGuid,
                                        const glm::vec3& position,
                                        std::uint32_t parentId,
                                        std::unordered_set<std::string>& activeStack) {
    const std::filesystem::path prefabPath = ResolvePrefabPath(assets, prefabKeyOrGuid);
    if (prefabPath.empty()) {
        return 0;
    }

    const std::string canonicalGuid = CanonicalPrefabToken(assets, prefabKeyOrGuid);
    if (!activeStack.insert(canonicalGuid).second) {
        return 0;
    }

    PrefabAsset asset;
    try {
        asset = Scene::LoadPrefabAsset(prefabPath);
    } catch (...) {
        activeStack.erase(canonicalGuid);
        return 0;
    }

    if (asset.objects.empty()) {
        activeStack.erase(canonicalGuid);
        return 0;
    }

    // Identify nested prefab root indices inside this prefab asset so we expand their latest definition
    std::unordered_set<std::uint32_t> nestedOwnedSourceIds;
    for (std::size_t i = 1; i < asset.objects.size(); ++i) {
        const GameObject& node = asset.objects[i];
        if (node.prefab && !node.prefab->prefabGuid.empty() && node.prefab->prefabGuid != canonicalGuid) {
            if (!node.prefab->isRoot) {
                nestedOwnedSourceIds.insert(node.id);
            }
        }
    }

    std::unordered_map<std::uint32_t, std::uint32_t> idRemap;
    std::vector<std::uint32_t> createdIds;
    std::uint32_t newRootId = 0;

    for (std::size_t i = 0; i < asset.objects.size(); ++i) {
        const GameObject& src = asset.objects[i];

        // Descendants of a nested prefab are spawned fresh by the recursive call below
        if (nestedOwnedSourceIds.count(src.id) > 0) {
            continue;
        }

        const std::uint32_t resolvedParent = (i == 0)
            ? parentId
            : (idRemap.count(src.parent) > 0 ? idRemap.at(src.parent) : newRootId);

        if (i > 0 && src.prefab && src.prefab->isRoot &&
            !src.prefab->prefabGuid.empty() && src.prefab->prefabGuid != canonicalGuid) {
            const std::uint32_t nestedRootId = InstantiateLinkedInternal(
                scene, assets, src.prefab->prefabGuid, src.transform.position, resolvedParent, activeStack);
            if (nestedRootId != 0) {
                if (GameObject* nestedRoot = scene.Find(nestedRootId)) {
                    nestedRoot->transform = src.transform;
                    ApplyOverridesMapToObject(*nestedRoot, src.prefab->overrides, false);
                }
                // Stamp outer prefab ownership onto every node in the nested subtree
                for (std::uint32_t nid : CollectSubtreeOrder(scene, nestedRootId)) {
                    if (GameObject* nobj = scene.Find(nid); nobj && nobj->prefab) {
                        nobj->prefab->outerPrefabGuid = canonicalGuid;
                        nobj->prefab->outerSourceObjectId = (nid == nestedRootId) ? src.id : 0u;
                        nobj->prefab->outerInstanceRootId = newRootId;
                    }
                    createdIds.push_back(nid);
                }
                idRemap[src.id] = nestedRootId;
                continue;
            }
        }

        GameObject obj = src;
        const std::uint32_t srcId = src.id;
        obj.id = 0;
        obj.parent = resolvedParent;
        if (i == 0) {
            obj.transform.position = position;
        }

        PrefabInstanceData link;
        link.prefabGuid = canonicalGuid;
        link.sourceObjectId = (srcId != 0) ? srcId : static_cast<std::uint32_t>(i + 1);
        link.isRoot = (i == 0);
        obj.prefab = link;

        const std::uint32_t newId = scene.Add(std::move(obj));
        if (i == 0) {
            newRootId = newId;
        }
        if (GameObject* added = scene.Find(newId); added && added->prefab) {
            added->prefab->instanceRootId = newRootId;
        }
        if (srcId != 0) {
            idRemap[srcId] = newId;
        }
        createdIds.push_back(newId);
    }

    for (std::uint32_t id : createdIds) {
        if (GameObject* obj = scene.Find(id)) {
            RemapInternalScriptRefs(*obj, idRemap);
        }
    }

    activeStack.erase(canonicalGuid);
    return newRootId;
}

bool RefreshInstanceFromAsset(Scene& scene,
                              const AssetManager& assets,
                              std::uint32_t instanceRootId,
                              bool preserveExistingOverrides,
                              std::vector<std::uint32_t>* outAffectedIds) {
    GameObject* rootObj = scene.Find(instanceRootId);
    if (!rootObj || !rootObj->prefab || !rootObj->prefab->isRoot) {
        return false;
    }

    const std::string prefabGuid = rootObj->prefab->prefabGuid;
    const std::filesystem::path prefabPath = ResolvePrefabPath(assets, prefabGuid);
    if (prefabPath.empty()) {
        return false;
    }

    PrefabAsset asset;
    try {
        asset = Scene::LoadPrefabAsset(prefabPath);
    } catch (...) {
        return false;
    }

    std::unordered_map<std::uint32_t, const GameObject*> sourceById;
    for (const GameObject& src : asset.objects) {
        sourceById[src.id] = &src;
    }

    // Build sourceId -> live sceneId map for this instance so script refs remap cleanly
    const std::vector<std::uint32_t> owned = CollectOwnedNodes(scene, instanceRootId);
    std::unordered_map<std::uint32_t, std::uint32_t> sourceToLive;
    for (std::uint32_t id : owned) {
        const GameObject* obj = scene.Find(id);
        if (!obj || !obj->prefab) continue;
        const std::uint32_t srcId = SourceIdForOwner(*obj->prefab, instanceRootId);
        if (srcId != 0) {
            sourceToLive[srcId] = id;
        }
    }

    for (std::uint32_t id : owned) {
        GameObject* live = scene.Find(id);
        if (!live || !live->prefab) continue;

        // Nested prefab children owned by an inner prefab are refreshed by their own prefab asset
        if (live->prefab->instanceRootId != instanceRootId) {
            continue;
        }

        const auto srcIt = sourceById.find(live->prefab->sourceObjectId);
        if (srcIt == sourceById.end()) {
            continue;
        }

        const std::uint32_t savedId = live->id;
        const std::uint32_t savedParent = live->parent;
        const glm::vec3 savedPos = live->transform.position;
        PrefabInstanceData savedLink = *live->prefab;
        const std::map<std::string, std::string> preservedOverrides =
            preserveExistingOverrides ? savedLink.overrides : std::map<std::string, std::string>{};

        GameObject rebuilt = *srcIt->second;
        rebuilt.id = savedId;
        rebuilt.parent = savedParent;
        if (savedLink.isRoot) {
            rebuilt.transform.position = savedPos;
        }
        savedLink.overrides = preservedOverrides;
        rebuilt.prefab = savedLink;

        RemapInternalScriptRefs(rebuilt, sourceToLive);
        if (preserveExistingOverrides && !preservedOverrides.empty()) {
            ApplyOverridesMapToObject(rebuilt, preservedOverrides, savedLink.isRoot);
        }

        *live = std::move(rebuilt);
        scene.MarkTransformDirty(savedId);
        if (outAffectedIds) {
            outAffectedIds->push_back(savedId);
        }
    }

    return true;
}

} // namespace

void EncodePrefabData(const GameObject& object, Json& data) {
    if (!object.prefab) {
        return;
    }
    const PrefabInstanceData& p = *object.prefab;
    Json obj = {
        {"guid", p.prefabGuid},
        {"sourceId", p.sourceObjectId},
        {"instanceRootId", p.instanceRootId},
        {"isRoot", p.isRoot}
    };
    if (!p.outerPrefabGuid.empty()) {
        obj["outerGuid"] = p.outerPrefabGuid;
        obj["outerSourceId"] = p.outerSourceObjectId;
        obj["outerInstanceRootId"] = p.outerInstanceRootId;
    }
    if (!p.overrides.empty()) {
        Json ov = Json::object();
        for (const auto& [k, v] : p.overrides) {
            ov[k] = v;
        }
        obj["overrides"] = ov;
    }
    data["prefab"] = obj;
}

void DecodePrefabData(const Json& data, GameObject& object) {
    if (!data.contains("prefab") || !data.at("prefab").is_object()) {
        return;
    }
    const Json& p = data.at("prefab");
    PrefabInstanceData link;
    link.prefabGuid = p.value("guid", std::string{});
    link.sourceObjectId = p.value("sourceId", std::uint32_t{0});
    link.instanceRootId = p.value("instanceRootId", std::uint32_t{0});
    link.isRoot = p.value("isRoot", false);
    link.outerPrefabGuid = p.value("outerGuid", std::string{});
    link.outerSourceObjectId = p.value("outerSourceId", std::uint32_t{0});
    link.outerInstanceRootId = p.value("outerInstanceRootId", std::uint32_t{0});

    if (p.contains("overrides") && p.at("overrides").is_object()) {
        for (const auto& item : p.at("overrides").items()) {
            if (item.value().is_string()) {
                link.overrides[item.key()] = item.value().get<std::string>();
            }
        }
    }
    if (!link.prefabGuid.empty()) {
        object.prefab = std::move(link);
    }
}

std::uint32_t PrefabSystem::InstantiateLinked(Scene& scene,
                                              const AssetManager& assets,
                                              const std::string& prefabKeyOrGuid,
                                              const glm::vec3& position,
                                              std::uint32_t parentId) {
    std::unordered_set<std::string> activeStack;
    return InstantiateLinkedInternal(scene, assets, prefabKeyOrGuid, position, parentId, activeStack);
}

bool PrefabSystem::SaveAndLinkPrefab(Scene& scene,
                                     AssetManager& assets,
                                     std::uint32_t rootId,
                                     const std::filesystem::path& path) {
    if (!scene.Find(rootId)) {
        return false;
    }

    std::unordered_map<std::uint32_t, std::uint32_t> sceneToSource;
    WritePrefabFileFromSubtree(scene, rootId, {}, path, sceneToSource);
    assets.Scan();

    std::error_code ec;
    const std::filesystem::path rel = std::filesystem::relative(path, assets.Root(), ec);
    const std::string key = ec ? path.filename().u8string() : rel.generic_u8string();
    const std::string canonicalGuid = CanonicalPrefabToken(assets, key);

    for (const auto& [sceneId, sourceId] : sceneToSource) {
        GameObject* obj = scene.Find(sceneId);
        if (!obj) continue;
        const bool alreadyNested = obj->prefab && !obj->prefab->prefabGuid.empty() &&
                                   obj->prefab->prefabGuid != canonicalGuid &&
                                   obj->prefab->instanceRootId != rootId;
        if (alreadyNested) {
            obj->prefab->outerPrefabGuid = canonicalGuid;
            obj->prefab->outerSourceObjectId = sourceId;
            obj->prefab->outerInstanceRootId = rootId;
        } else {
            PrefabInstanceData link;
            link.prefabGuid = canonicalGuid;
            link.sourceObjectId = sourceId;
            link.instanceRootId = rootId;
            link.isRoot = (sceneId == rootId);
            obj->prefab = std::move(link);
        }
    }
    return true;
}

std::uint32_t PrefabSystem::FindInstanceRoot(const Scene& scene, std::uint32_t objectId) {
    const GameObject* obj = scene.Find(objectId);
    if (!obj || !obj->prefab) {
        return 0;
    }
    if (obj->prefab->instanceRootId != 0 && scene.Find(obj->prefab->instanceRootId) != nullptr) {
        return obj->prefab->instanceRootId;
    }
    return obj->prefab->isRoot ? obj->id : 0;
}

std::vector<PrefabFieldOverride> PrefabSystem::ComputeOverrides(Scene& scene,
                                                                const AssetManager& assets,
                                                                std::uint32_t instanceRootId) {
    std::vector<PrefabFieldOverride> result;
    const GameObject* rootObj = scene.Find(instanceRootId);
    if (!rootObj || !rootObj->prefab || !rootObj->prefab->isRoot) {
        return result;
    }

    const std::filesystem::path prefabPath = ResolvePrefabPath(assets, rootObj->prefab->prefabGuid);
    if (prefabPath.empty()) {
        return result;
    }

    PrefabAsset asset;
    try {
        asset = Scene::LoadPrefabAsset(prefabPath);
    } catch (...) {
        return result;
    }

    std::unordered_map<std::uint32_t, Json> sourceJsonById;
    for (const GameObject& src : asset.objects) {
        sourceJsonById[src.id] = Json::parse(Scene::EncodeObjectJson(src));
    }

    const std::vector<std::uint32_t> owned = CollectOwnedNodes(scene, instanceRootId);
    for (std::uint32_t id : owned) {
        GameObject* live = scene.Find(id);
        if (!live || !live->prefab || live->prefab->instanceRootId != instanceRootId) {
            continue;
        }
        const auto srcIt = sourceJsonById.find(live->prefab->sourceObjectId);
        if (srcIt == sourceJsonById.end()) {
            continue;
        }

        const Json& srcJson = srcIt->second;
        const Json liveJson = Json::parse(Scene::EncodeObjectJson(*live));
        const bool isRoot = live->prefab->isRoot;

        std::unordered_set<std::string> keys;
        for (const auto& item : srcJson.items()) {
            if (!IsIgnoredDiffKey(item.key())) keys.insert(item.key());
        }
        for (const auto& item : liveJson.items()) {
            if (!IsIgnoredDiffKey(item.key())) keys.insert(item.key());
        }

        std::map<std::string, std::string> updatedOverrides;
        for (const std::string& fieldKey : keys) {
            const Json srcVal = NormalizedFieldForDiff(srcJson, fieldKey, isRoot);
            const Json liveVal = NormalizedFieldForDiff(liveJson, fieldKey, isRoot);
            if (!JsonNearlyEqual(srcVal, liveVal)) {
                const std::string liveDump = liveVal.dump();
                updatedOverrides[fieldKey] = liveDump;
                result.push_back({live->id, live->name, fieldKey, srcVal.dump(), liveDump});
            }
        }
        live->prefab->overrides = std::move(updatedOverrides);
    }

    return result;
}

bool PrefabSystem::ApplyInstance(Scene& scene,
                                 const AssetManager& assets,
                                 std::uint32_t instanceRootId,
                                 std::vector<std::uint32_t>* outAffectedIds) {
    GameObject* rootObj = scene.Find(instanceRootId);
    if (!rootObj || !rootObj->prefab || !rootObj->prefab->isRoot) {
        return false;
    }

    const std::string prefabGuid = rootObj->prefab->prefabGuid;
    const std::filesystem::path prefabPath = ResolvePrefabPath(assets, prefabGuid);
    if (prefabPath.empty()) {
        return false;
    }

    // Refresh override maps on sibling instances before overwriting the asset so their overrides are preserved
    for (const GameObject& obj : scene.objects) {
        if (obj.id != instanceRootId && obj.prefab && obj.prefab->isRoot &&
            CanonicalPrefabToken(assets, obj.prefab->prefabGuid) == CanonicalPrefabToken(assets, prefabGuid)) {
            ComputeOverrides(scene, assets, obj.id);
        }
    }

    std::unordered_map<std::uint32_t, std::uint32_t> sceneToSource;
    try {
        WritePrefabFileFromSubtree(scene, instanceRootId, prefabGuid, prefabPath, sceneToSource);
    } catch (...) {
        return false;
    }

    for (const auto& [sceneId, sourceId] : sceneToSource) {
        if (GameObject* obj = scene.Find(sceneId); obj && obj->prefab && obj->prefab->instanceRootId == instanceRootId) {
            obj->prefab->sourceObjectId = sourceId;
            obj->prefab->overrides.clear();
        }
    }

    PropagatePrefabChanges(scene, assets, prefabGuid, instanceRootId, outAffectedIds);
    return true;
}

bool PrefabSystem::RevertInstance(Scene& scene,
                                  const AssetManager& assets,
                                  std::uint32_t instanceRootId,
                                  std::vector<std::uint32_t>* outAffectedIds) {
    return RefreshInstanceFromAsset(scene, assets, instanceRootId, false, outAffectedIds);
}

bool PrefabSystem::RevertField(Scene& scene,
                               const AssetManager& assets,
                               std::uint32_t objectId,
                               const std::string& fieldKey) {
    GameObject* live = scene.Find(objectId);
    if (!live || !live->prefab || IsIgnoredDiffKey(fieldKey)) {
        return false;
    }

    const std::filesystem::path prefabPath = ResolvePrefabPath(assets, live->prefab->prefabGuid);
    if (prefabPath.empty()) {
        return false;
    }

    PrefabAsset asset;
    try {
        asset = Scene::LoadPrefabAsset(prefabPath);
    } catch (...) {
        return false;
    }

    const GameObject* srcNode = nullptr;
    for (const GameObject& src : asset.objects) {
        if (src.id == live->prefab->sourceObjectId) {
            srcNode = &src;
            break;
        }
    }
    if (!srcNode) {
        return false;
    }

    const std::uint32_t savedId = live->id;
    const std::uint32_t savedParent = live->parent;
    const glm::vec3 savedPos = live->transform.position;
    PrefabInstanceData savedLink = *live->prefab;

    const Json srcJson = Json::parse(Scene::EncodeObjectJson(*srcNode));
    Json liveJson = Json::parse(Scene::EncodeObjectJson(*live));
    if (srcJson.contains(fieldKey)) {
        liveJson[fieldKey] = srcJson.at(fieldKey);
    } else {
        liveJson.erase(fieldKey);
    }

    GameObject decoded = Scene::DecodeObjectJson(liveJson.dump());
    decoded.id = savedId;
    decoded.parent = savedParent;
    if (savedLink.isRoot) {
        decoded.transform.position = savedPos;
    }
    savedLink.overrides.erase(fieldKey);
    decoded.prefab = std::move(savedLink);

    *live = std::move(decoded);
    scene.MarkTransformDirty(savedId);
    return true;
}

bool PrefabSystem::UnpackInstance(Scene& scene,
                                  std::uint32_t instanceRootId,
                                  bool completely,
                                  std::vector<std::uint32_t>* outAffectedIds) {
    GameObject* rootObj = scene.Find(instanceRootId);
    if (!rootObj || !rootObj->prefab || !rootObj->prefab->isRoot) {
        return false;
    }

    const std::vector<std::uint32_t> subtree = CollectSubtreeOrder(scene, instanceRootId);
    for (std::uint32_t id : subtree) {
        GameObject* obj = scene.Find(id);
        if (!obj || !obj->prefab) continue;

        if (completely) {
            obj->prefab.reset();
            if (outAffectedIds) outAffectedIds->push_back(id);
            continue;
        }

        if (obj->prefab->instanceRootId == instanceRootId) {
            obj->prefab.reset();
            if (outAffectedIds) outAffectedIds->push_back(id);
        } else if (obj->prefab->outerInstanceRootId == instanceRootId) {
            // Promote nested prefab child to an independent top-level linked prefab
            obj->prefab->outerPrefabGuid.clear();
            obj->prefab->outerSourceObjectId = 0;
            obj->prefab->outerInstanceRootId = 0;
            if (outAffectedIds) outAffectedIds->push_back(id);
        }
    }

    return true;
}

std::size_t PrefabSystem::PropagatePrefabChanges(Scene& scene,
                                                 const AssetManager& assets,
                                                 const std::string& prefabKeyOrGuid,
                                                 std::uint32_t skipInstanceRootId,
                                                 std::vector<std::uint32_t>* outAffectedIds) {
    const std::string targetGuid = CanonicalPrefabToken(assets, prefabKeyOrGuid);
    std::vector<std::uint32_t> roots;
    for (const GameObject& obj : scene.objects) {
        if (obj.id != skipInstanceRootId && obj.prefab && obj.prefab->isRoot &&
            CanonicalPrefabToken(assets, obj.prefab->prefabGuid) == targetGuid) {
            roots.push_back(obj.id);
        }
    }

    std::size_t updated = 0;
    for (std::uint32_t rootId : roots) {
        if (RefreshInstanceFromAsset(scene, assets, rootId, true, outAffectedIds)) {
            ++updated;
        }
    }
    return updated;
}
