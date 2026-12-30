#pragma once

#include "Component.h"
#include "EngineExport.h"
#include "Scene.h"

#include <cstdint>
#include <filesystem>
#include <unordered_map>

class AssetManager;

using SceneLoadedCallback = void (*)(void* userData);

// Lightweight, ABI-safe handle to an asynchronous scene load operation.
// Safe to use from both engine code and GameModule C++ scripts.
class AsyncSceneLoadOperation
{
public:
    AsyncSceneLoadOperation() = default;
    ENGINE_API explicit AsyncSceneLoadOperation(std::uint64_t id) noexcept;

    ENGINE_API bool IsValid() const noexcept;
    ENGINE_API float GetProgress() const noexcept;        // 0.0..1.0 based on real loading work
    ENGINE_API bool IsIndeterminate() const noexcept;     // true during phases that cannot be finely metered
    ENGINE_API const char* GetPhaseName() const noexcept; // human-readable current phase
    ENGINE_API bool IsDone() const noexcept;              // true when Completed or Failed
    ENGINE_API bool HasFailed() const noexcept;
    ENGINE_API const char* GetError() const noexcept;

    ENGINE_API void SetAllowSceneActivation(bool allow) noexcept;
    ENGINE_API bool GetAllowSceneActivation() const noexcept;
    ENGINE_API bool IsReadyToActivate() const noexcept;

    std::uint64_t Id() const noexcept { return operationId; }

    // Backward-compatible boolean conversion: true if a valid, non-failed operation was started.
    operator bool() const noexcept { return IsValid() && !HasFailed(); }

private:
    std::uint64_t operationId = 0;
};

class SceneManager
{
public:
    SceneManager() = delete;

    // Runtime/Editor lifecycle binding (called on Play start/stop or by ZealPlayer).
    ENGINE_API static void Bind(Scene* activeScene,
                                const std::filesystem::path& projectRoot,
                                SceneLoadedCallback onSceneLoaded = nullptr,
                                void* userData = nullptr,
                                AssetManager* assetManager = nullptr);
    ENGINE_API static void SetAssetManager(AssetManager* assetManager);
    ENGINE_API static void Unbind();

    // Active scene metadata.
    ENGINE_API static void SetActiveSceneName(const char* name);
    ENGINE_API static const char* GetActiveSceneName();

    // Marks an object (and its descendants) to survive scene transitions.
    ENGINE_API static void DontDestroyOnLoad(ScriptGameObject object);

    // Loads a scene synchronously by full path, relative path, or short name (e.g. "Level2").
    ENGINE_API static bool LoadScene(const char* sceneKeyOrPath);

    // Starts an asynchronous scene load (background JSON parse + parallel asset decode + time-sliced GPU upload).
    ENGINE_API static AsyncSceneLoadOperation LoadSceneAsync(const char* sceneKeyOrPath);

    // Returns the most recently started async load operation (or invalid handle if none).
    ENGINE_API static AsyncSceneLoadOperation GetCurrentOperation();

    // Async load status (0.0 -> 1.0) and main-thread frame boundary pump.
    // maxGpuUploadBudgetMs controls time-slicing of main-thread GPU uploads per frame.
    ENGINE_API static bool IsLoading();
    ENGINE_API static float GetProgress();
    ENGINE_API static bool IsIndeterminate();
    ENGINE_API static const char* GetPhaseName();
    ENGINE_API static bool Pump(double maxGpuUploadBudgetMs = 8.0);

    // Old-to-new ID map for DontDestroyOnLoad objects from the most recent scene transition.
    ENGINE_API static const std::unordered_map<uint32_t, uint32_t>& LastPersistentIdMap();
};
