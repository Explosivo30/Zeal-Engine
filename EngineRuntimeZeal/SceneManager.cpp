#include "SceneManager.h"
#include "Assets.h"
#include "Debug.h"
#include "LoadProfiler.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

enum class AsyncPhase {
    None = 0,
    LoadingScene,
    PreloadingAssets,
    UploadingGpu,
    ReadyToActivate,
    ActivatingScene,
    Completed,
    Failed
};

const char* PhaseDisplayName(AsyncPhase phase) noexcept {
    switch (phase) {
    case AsyncPhase::None:             return "";
    case AsyncPhase::LoadingScene:     return "Loading scene data...";
    case AsyncPhase::PreloadingAssets: return "Decoding assets...";
    case AsyncPhase::UploadingGpu:     return "Preparing GPU resources...";
    case AsyncPhase::ReadyToActivate:  return "Ready to enter scene...";
    case AsyncPhase::ActivatingScene:  return "Initializing scene...";
    case AsyncPhase::Completed:        return "Ready";
    case AsyncPhase::Failed:           return "Load failed";
    }
    return "";
}

struct AsyncOpState {
    std::uint64_t id = 0;
    std::string sceneName;
    std::atomic<AsyncPhase> phase{ AsyncPhase::None };
    std::atomic<float> progress{ 0.0f };
    std::atomic<bool> indeterminate{ true };
    std::atomic<bool> done{ false };
    std::atomic<bool> failed{ false };
    std::atomic<bool> allowActivation{ true };
    std::atomic<bool> cancel{ false };

    std::atomic<std::size_t> decodeCompleted{ 0 };
    std::atomic<std::size_t> decodeTotal{ 0 };

    std::mutex errorMutex;
    std::string errorMessage;

    std::future<Scene> sceneFuture;
    std::unique_ptr<Scene> parsedScene;

    std::shared_ptr<PreparedAssetBatch> preparedBatch;
    std::future<void> decodeFuture;
};

Scene* g_activeScene = nullptr;
AssetManager* g_assetManager = nullptr;
std::filesystem::path g_projectRoot;
SceneLoadedCallback g_onSceneLoaded = nullptr;
void* g_callbackUserData = nullptr;
std::string g_activeSceneName;
std::unordered_map<uint32_t, uint32_t> g_lastPersistentIdMap;

std::mutex g_opsMutex;
std::uint64_t g_nextOpId = 1;
std::unordered_map<std::uint64_t, std::shared_ptr<AsyncOpState>> g_ops;
std::shared_ptr<AsyncOpState> g_currentOp;

std::shared_ptr<AsyncOpState> FindOp(std::uint64_t id) {
    if (id == 0) return nullptr;
    std::lock_guard<std::mutex> lock(g_opsMutex);
    const auto it = g_ops.find(id);
    return (it != g_ops.end()) ? it->second : nullptr;
}

void PruneOldOpsLocked() {
    // Keep up to 32 recent operation records so handles remain valid after completion.
    if (g_ops.size() <= 32) return;
    std::uint64_t oldestId = 0;
    for (const auto& [id, op] : g_ops) {
        if (op == g_currentOp) continue;
        if (oldestId == 0 || id < oldestId) oldestId = id;
    }
    if (oldestId != 0) g_ops.erase(oldestId);
}

void FailOp(const std::shared_ptr<AsyncOpState>& op, const std::string& message) {
    if (!op) return;
    {
        std::lock_guard<std::mutex> lock(op->errorMutex);
        op->errorMessage = message;
    }
    op->failed.store(true, std::memory_order_release);
    op->indeterminate.store(false, std::memory_order_release);
    op->phase.store(AsyncPhase::Failed, std::memory_order_release);
    op->done.store(true, std::memory_order_release);
    Debug::LogError(("SceneManager::LoadSceneAsync error: " + message).c_str());
}

void DrainActiveOperation() {
    std::shared_ptr<AsyncOpState> op;
    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        op = g_currentOp;
    }
    if (!op) return;
    op->cancel.store(true, std::memory_order_release);
    if (op->sceneFuture.valid()) {
        try { (void)op->sceneFuture.get(); } catch (...) {}
    }
    if (op->decodeFuture.valid()) {
        try { op->decodeFuture.get(); } catch (...) {}
    }
}

// Resolves a full path, relative path, or short name (e.g. "Level2" -> Assets/Scenes/Level2.zealscene).
std::filesystem::path ResolveScenePath(const char* sceneKeyOrPath)
{
    if (sceneKeyOrPath == nullptr || sceneKeyOrPath[0] == '\0')
    {
        return {};
    }

    const std::filesystem::path raw = std::filesystem::u8path(sceneKeyOrPath);
    if (raw.is_absolute() && std::filesystem::is_regular_file(raw))
    {
        return raw;
    }

    if (!g_projectRoot.empty())
    {
        const std::filesystem::path direct = g_projectRoot / raw;
        if (std::filesystem::is_regular_file(direct))
        {
            return direct;
        }

        std::filesystem::path named = g_projectRoot / "Assets" / "Scenes" / raw;
        if (named.extension().empty())
        {
            named += ".zealscene";
        }
        if (std::filesystem::is_regular_file(named))
        {
            return named;
        }
    }

    return raw;
}

void CollectSceneAssets(const Scene& scene,
                        std::vector<std::string>& outMeshes,
                        std::vector<std::string>& outSkinned,
                        std::vector<std::string>& outMaterials,
                        std::vector<std::pair<std::string, bool>>& outTextures)
{
    for (const GameObject& obj : scene.objects) {
        if (!obj.mesh.empty() && obj.mesh != "builtin:cube" && obj.mesh != "builtin:cloth_plane") {
            outMeshes.push_back(obj.mesh);
        }
        if (!obj.texture.empty()) {
            outTextures.emplace_back(obj.texture, true);
        }
        for (const std::string& mat : obj.materials) {
            if (!mat.empty()) outMaterials.push_back(mat);
        }
        if (obj.skinnedMesh) {
            if (!obj.skinnedMesh->modelAsset.empty()) {
                outSkinned.push_back(obj.skinnedMesh->modelAsset);
            }
            for (const std::string& mat : obj.skinnedMesh->materials) {
                if (!mat.empty()) outMaterials.push_back(mat);
            }
        }
        if (obj.decal && !obj.decal->texture.empty()) {
            outTextures.emplace_back(obj.decal->texture, true);
        }
        if (obj.particleSystem && !obj.particleSystem->texture.empty()) {
            outTextures.emplace_back(obj.particleSystem->texture, true);
        }
        if (obj.uiImage && !obj.uiImage->texture.empty()) {
            outTextures.emplace_back(obj.uiImage->texture, true);
        }
    }
}

// Replaces *g_activeScene with loadedScene while preserving DontDestroyOnLoad subtrees.
void ApplyLoadedScene(Scene&& loadedScene, const std::string& sceneName)
{
    if (g_activeScene == nullptr)
    {
        return;
    }

    // 1. Collect all DontDestroyOnLoad root objects and their descendants in parent-before-child order.
    std::unordered_set<uint32_t> markedIds;
    for (const GameObject& obj : g_activeScene->objects)
    {
        if (obj.dontDestroyOnLoad)
        {
            markedIds.insert(obj.id);
        }
    }

    std::vector<GameObject> persistent;
    std::unordered_set<uint32_t> collected;

    // Add persistent roots first (those whose parent is not also marked persistent)
    for (const GameObject& obj : g_activeScene->objects)
    {
        if (obj.dontDestroyOnLoad && markedIds.find(obj.parent) == markedIds.end() &&
            collected.insert(obj.id).second)
        {
            persistent.push_back(obj);
        }
    }
    // Fallback in case of cycles or orphan marked nodes
    for (const GameObject& obj : g_activeScene->objects)
    {
        if (obj.dontDestroyOnLoad && collected.insert(obj.id).second)
        {
            persistent.push_back(obj);
        }
    }
    // BFS collect all descendants of persistent objects
    for (std::size_t i = 0; i < persistent.size(); i++)
    {
        for (std::size_t c = 0; c < g_activeScene->objects.size(); c++)
        {
            const GameObject& child = g_activeScene->objects[c];
            if (child.parent == persistent[i].id && collected.insert(child.id).second)
            {
                persistent.push_back(child);
            }
        }
    }

    // 2. Swap in the newly loaded scene.
    *g_activeScene = std::move(loadedScene);

    // 3. Re-attach persistent objects with fresh IDs and remapped internal parent links.
    std::unordered_map<uint32_t, uint32_t> idMap;
    std::vector<uint32_t> newPersistentIds;
    newPersistentIds.reserve(persistent.size());
    for (std::size_t i = 0; i < persistent.size(); i++)
    {
        GameObject copy = std::move(persistent[i]);
        const uint32_t oldId = copy.id;
        copy.id = 0;

        const auto parentIt = idMap.find(copy.parent);
        copy.parent = (parentIt != idMap.end()) ? parentIt->second : 0;

        const uint32_t newId = g_activeScene->Add(std::move(copy));
        idMap[oldId] = newId;
        newPersistentIds.push_back(newId);
    }

    // 4. Remap internal GameObjectReferences on persistent objects.
    for (uint32_t newId : newPersistentIds)
    {
        GameObject* obj = g_activeScene->Find(newId);
        if (!obj) continue;
        for (auto& [scriptName, fields] : obj->scriptFields)
        {
            for (auto& [fieldName, value] : fields)
            {
                if (auto* ref = std::get_if<GameObjectReference>(&value))
                {
                    if (ref->id != 0)
                    {
                        const auto it = idMap.find(ref->id);
                        ref->id = (it != idMap.end()) ? it->second : 0;
                    }
                }
            }
        }
        for (auto& [scriptName, refs] : obj->scriptObjects)
        {
            for (auto& [fieldName, refId] : refs)
            {
                if (refId != 0)
                {
                    const auto it = idMap.find(refId);
                    refId = (it != idMap.end()) ? it->second : 0;
                }
            }
        }
    }

    g_lastPersistentIdMap = std::move(idMap);
    g_activeSceneName = sceneName;

    if (g_onSceneLoaded != nullptr)
    {
        g_onSceneLoaded(g_callbackUserData);
    }
    g_lastPersistentIdMap.clear();
}

} // namespace

// -----------------------------------------------------------------------------
// AsyncSceneLoadOperation
// -----------------------------------------------------------------------------

AsyncSceneLoadOperation::AsyncSceneLoadOperation(std::uint64_t id) noexcept
    : operationId(id) {}

bool AsyncSceneLoadOperation::IsValid() const noexcept {
    return FindOp(operationId) != nullptr;
}

float AsyncSceneLoadOperation::GetProgress() const noexcept {
    const auto op = FindOp(operationId);
    return op ? op->progress.load(std::memory_order_acquire) : 0.0f;
}

bool AsyncSceneLoadOperation::IsIndeterminate() const noexcept {
    const auto op = FindOp(operationId);
    return op ? op->indeterminate.load(std::memory_order_acquire) : false;
}

const char* AsyncSceneLoadOperation::GetPhaseName() const noexcept {
    const auto op = FindOp(operationId);
    return op ? PhaseDisplayName(op->phase.load(std::memory_order_acquire)) : "";
}

bool AsyncSceneLoadOperation::IsDone() const noexcept {
    const auto op = FindOp(operationId);
    return op ? op->done.load(std::memory_order_acquire) : true;
}

bool AsyncSceneLoadOperation::HasFailed() const noexcept {
    const auto op = FindOp(operationId);
    return op ? op->failed.load(std::memory_order_acquire) : false;
}

const char* AsyncSceneLoadOperation::GetError() const noexcept {
    const auto op = FindOp(operationId);
    if (!op) return "";
    std::lock_guard<std::mutex> lock(op->errorMutex);
    // Return thread-local copy so the pointer remains valid for the caller's immediate use.
    thread_local std::string tlsError;
    tlsError = op->errorMessage;
    return tlsError.c_str();
}

void AsyncSceneLoadOperation::SetAllowSceneActivation(bool allow) noexcept {
    if (const auto op = FindOp(operationId)) {
        op->allowActivation.store(allow, std::memory_order_release);
    }
}

bool AsyncSceneLoadOperation::GetAllowSceneActivation() const noexcept {
    const auto op = FindOp(operationId);
    return op ? op->allowActivation.load(std::memory_order_acquire) : true;
}

bool AsyncSceneLoadOperation::IsReadyToActivate() const noexcept {
    const auto op = FindOp(operationId);
    return op && op->phase.load(std::memory_order_acquire) == AsyncPhase::ReadyToActivate;
}

// -----------------------------------------------------------------------------
// SceneManager
// -----------------------------------------------------------------------------

void SceneManager::Bind(Scene* activeScene,
                        const std::filesystem::path& projectRoot,
                        SceneLoadedCallback onSceneLoaded,
                        void* userData,
                        AssetManager* assetManager)
{
    Unbind();
    g_activeScene = activeScene;
    g_projectRoot = projectRoot;
    g_onSceneLoaded = onSceneLoaded;
    g_callbackUserData = userData;
    g_assetManager = assetManager;
}

void SceneManager::SetAssetManager(AssetManager* assetManager)
{
    g_assetManager = assetManager;
}

void SceneManager::Unbind()
{
    DrainActiveOperation();

    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        g_currentOp.reset();
        g_ops.clear();
    }

    g_activeScene = nullptr;
    g_assetManager = nullptr;
    g_projectRoot.clear();
    g_onSceneLoaded = nullptr;
    g_callbackUserData = nullptr;
    g_activeSceneName.clear();
    g_lastPersistentIdMap.clear();
}

void SceneManager::SetActiveSceneName(const char* name)
{
    g_activeSceneName = (name != nullptr) ? name : "";
}

const char* SceneManager::GetActiveSceneName()
{
    return g_activeSceneName.c_str();
}

void SceneManager::DontDestroyOnLoad(ScriptGameObject object)
{
    object.DontDestroyOnLoad();
}

bool SceneManager::LoadScene(const char* sceneKeyOrPath)
{
    if (g_activeScene == nullptr)
    {
        Debug::LogError("SceneManager::LoadScene failed: no active scene bound.");
        return false;
    }

    const std::filesystem::path resolved = ResolveScenePath(sceneKeyOrPath);
    if (!std::filesystem::is_regular_file(resolved))
    {
        Debug::LogError(("SceneManager::LoadScene: scene not found: " + resolved.u8string()).c_str());
        return false;
    }

    DrainActiveOperation();
    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        g_currentOp.reset();
    }

    try
    {
        Scene loaded;
        {
            const Zeal::ScopedLoadTimer parseTimer(Zeal::LoadMetricCategory::SceneDeserialize, 1);
            loaded = Scene::Load(resolved);
        }
        ApplyLoadedScene(std::move(loaded), resolved.stem().u8string());
        return true;
    }
    catch (const std::exception& e)
    {
        Debug::LogError((std::string("SceneManager::LoadScene error: ") + e.what()).c_str());
        return false;
    }
}

AsyncSceneLoadOperation SceneManager::LoadSceneAsync(const char* sceneKeyOrPath)
{
    auto createFailedOp = [](const std::string& err) -> AsyncSceneLoadOperation {
        auto op = std::make_shared<AsyncOpState>();
        {
            std::lock_guard<std::mutex> lock(g_opsMutex);
            op->id = g_nextOpId++;
            g_ops[op->id] = op;
            PruneOldOpsLocked();
        }
        FailOp(op, err);
        return AsyncSceneLoadOperation(op->id);
    };

    if (g_activeScene == nullptr)
    {
        return createFailedOp("No active scene bound.");
    }

    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        if (g_currentOp && !g_currentOp->done.load(std::memory_order_acquire))
        {
            Debug::LogWarning("SceneManager::LoadSceneAsync ignored: another scene is already loading.");
            return AsyncSceneLoadOperation(0);
        }
    }

    const std::filesystem::path resolved = ResolveScenePath(sceneKeyOrPath);
    if (resolved.empty() || !std::filesystem::is_regular_file(resolved))
    {
        return createFailedOp("Scene not found: " + (resolved.empty() ? std::string("<empty>") : resolved.u8string()));
    }

    auto op = std::make_shared<AsyncOpState>();
    op->sceneName = resolved.stem().u8string();
    op->phase.store(AsyncPhase::LoadingScene, std::memory_order_release);
    op->progress.store(0.02f, std::memory_order_release);
    op->indeterminate.store(true, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        op->id = g_nextOpId++;
        g_ops[op->id] = op;
        g_currentOp = op;
        PruneOldOpsLocked();
    }

    // Stage 1: Parse the scene file on a background thread.
    op->sceneFuture = std::async(std::launch::async, [resolved]() -> Scene {
        const Zeal::ScopedLoadTimer parseTimer(Zeal::LoadMetricCategory::SceneDeserialize, 1);
        return Scene::Load(resolved);
    });

    return AsyncSceneLoadOperation(op->id);
}

AsyncSceneLoadOperation SceneManager::GetCurrentOperation()
{
    std::lock_guard<std::mutex> lock(g_opsMutex);
    return g_currentOp ? AsyncSceneLoadOperation(g_currentOp->id) : AsyncSceneLoadOperation(0);
}

bool SceneManager::IsLoading()
{
    std::lock_guard<std::mutex> lock(g_opsMutex);
    return g_currentOp && !g_currentOp->done.load(std::memory_order_acquire);
}

float SceneManager::GetProgress()
{
    std::lock_guard<std::mutex> lock(g_opsMutex);
    return g_currentOp ? g_currentOp->progress.load(std::memory_order_acquire) : 0.0f;
}

bool SceneManager::IsIndeterminate()
{
    std::lock_guard<std::mutex> lock(g_opsMutex);
    return g_currentOp ? g_currentOp->indeterminate.load(std::memory_order_acquire) : false;
}

const char* SceneManager::GetPhaseName()
{
    std::lock_guard<std::mutex> lock(g_opsMutex);
    return g_currentOp ? PhaseDisplayName(g_currentOp->phase.load(std::memory_order_acquire)) : "";
}

bool SceneManager::Pump(double maxGpuUploadBudgetMs)
{
    std::shared_ptr<AsyncOpState> op;
    {
        std::lock_guard<std::mutex> lock(g_opsMutex);
        op = g_currentOp;
    }
    if (!op || op->done.load(std::memory_order_acquire))
    {
        return false;
    }

    const AsyncPhase currentPhase = op->phase.load(std::memory_order_acquire);

    // Stage 1 -> Stage 2: Scene JSON parse finished
    if (currentPhase == AsyncPhase::LoadingScene)
    {
        if (!op->sceneFuture.valid() ||
            op->sceneFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
        {
            return false;
        }

        try
        {
            op->parsedScene = std::make_unique<Scene>(op->sceneFuture.get());
        }
        catch (const std::exception& e)
        {
            FailOp(op, e.what());
            return false;
        }

        // Prepare parallel asset decode batch if an AssetManager is bound.
        if (g_assetManager != nullptr)
        {
            std::vector<std::string> meshes, skinned, materials;
            std::vector<std::pair<std::string, bool>> textures;
            CollectSceneAssets(*op->parsedScene, meshes, skinned, materials, textures);
            op->preparedBatch = g_assetManager->CreatePreparedBatch(meshes, skinned, materials, textures);

            const std::size_t totalItems = AssetManager::PreparedBatchTotalItems(*op->preparedBatch);
            if (totalItems > 0)
            {
                op->decodeCompleted.store(0, std::memory_order_release);
                op->decodeTotal.store(totalItems, std::memory_order_release);
                op->phase.store(AsyncPhase::PreloadingAssets, std::memory_order_release);
                op->progress.store(0.15f, std::memory_order_release);
                op->indeterminate.store(false, std::memory_order_release);

                auto batch = op->preparedBatch;
                op->decodeFuture = std::async(std::launch::async, [op, batch]() {
                    AssetManager::DecodePreparedBatch(*batch, &op->decodeCompleted, &op->decodeTotal, &op->cancel);
                });
                return false;
            }
        }

        // No external assets to decode -> jump straight to activation readiness.
        op->progress.store(0.95f, std::memory_order_release);
        op->indeterminate.store(false, std::memory_order_release);
        op->phase.store(AsyncPhase::ReadyToActivate, std::memory_order_release);
        // Fall through to ReadyToActivate check below.
    }

    // Stage 2: Parallel background asset decoding
    if (op->phase.load(std::memory_order_acquire) == AsyncPhase::PreloadingAssets)
    {
        const std::size_t total = op->decodeTotal.load(std::memory_order_acquire);
        const std::size_t completed = op->decodeCompleted.load(std::memory_order_acquire);
        const float ratio = (total > 0)
            ? std::clamp(static_cast<float>(completed) / static_cast<float>(total), 0.0f, 1.0f)
            : 1.0f;
        op->progress.store(0.15f + 0.55f * ratio, std::memory_order_release);

        if (!op->decodeFuture.valid() ||
            op->decodeFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
        {
            return false;
        }

        try
        {
            op->decodeFuture.get();
        }
        catch (const std::exception& e)
        {
            FailOp(op, e.what());
            return false;
        }

        op->phase.store(AsyncPhase::UploadingGpu, std::memory_order_release);
        op->progress.store(0.70f, std::memory_order_release);
        op->indeterminate.store(false, std::memory_order_release);
    }

    // Stage 3: Main-thread time-sliced GPU upload & cache commit
    if (op->phase.load(std::memory_order_acquire) == AsyncPhase::UploadingGpu)
    {
        if (g_assetManager != nullptr && op->preparedBatch)
        {
            std::size_t committed = 0;
            std::size_t total = 0;
            const bool finished = g_assetManager->CommitPreparedBatchSlice(
                *op->preparedBatch, maxGpuUploadBudgetMs, &committed, &total);
            const float ratio = (total > 0)
                ? std::clamp(static_cast<float>(committed) / static_cast<float>(total), 0.0f, 1.0f)
                : 1.0f;
            op->progress.store(0.70f + 0.25f * ratio, std::memory_order_release);
            if (!finished)
            {
                return false;
            }
            op->preparedBatch.reset();
        }

        op->progress.store(0.95f, std::memory_order_release);
        op->indeterminate.store(false, std::memory_order_release);
        op->phase.store(AsyncPhase::ReadyToActivate, std::memory_order_release);
    }

    // Stage 4: Wait for allowSceneActivation == true, then activate on main thread
    if (op->phase.load(std::memory_order_acquire) == AsyncPhase::ReadyToActivate)
    {
        if (!op->allowActivation.load(std::memory_order_acquire))
        {
            return false;
        }

        op->phase.store(AsyncPhase::ActivatingScene, std::memory_order_release);
        op->indeterminate.store(true, std::memory_order_release);
        try
        {
            Scene loaded = std::move(*op->parsedScene);
            op->parsedScene.reset();
            ApplyLoadedScene(std::move(loaded), op->sceneName);
            op->progress.store(1.0f, std::memory_order_release);
            op->indeterminate.store(false, std::memory_order_release);
            op->phase.store(AsyncPhase::Completed, std::memory_order_release);
            op->done.store(true, std::memory_order_release);
            return true;
        }
        catch (const std::exception& e)
        {
            FailOp(op, e.what());
            return false;
        }
    }

    return false;
}

const std::unordered_map<uint32_t, uint32_t>& SceneManager::LastPersistentIdMap()
{
    return g_lastPersistentIdMap;
}
