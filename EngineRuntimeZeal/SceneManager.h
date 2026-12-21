#pragma once

#include "Component.h"
#include "EngineExport.h"
#include "Scene.h"

#include <filesystem>
#include <unordered_map>

using SceneLoadedCallback = void (*)(void* userData);

class SceneManager
{
public:
    SceneManager() = delete;

    // Runtime/Editor lifecycle binding (called on Play start/stop or by ZealPlayer).
    ENGINE_API static void Bind(Scene* activeScene,
                                const std::filesystem::path& projectRoot,
                                SceneLoadedCallback onSceneLoaded = nullptr,
                                void* userData = nullptr);
    ENGINE_API static void Unbind();

    // Active scene metadata.
    ENGINE_API static void SetActiveSceneName(const char* name);
    ENGINE_API static const char* GetActiveSceneName();

    // Marks an object (and its descendants) to survive scene transitions.
    ENGINE_API static void DontDestroyOnLoad(ScriptGameObject object);

    // Loads a scene by full path, relative path, or short name (e.g. "Level2").
    ENGINE_API static bool LoadScene(const char* sceneKeyOrPath);
    ENGINE_API static bool LoadSceneAsync(const char* sceneKeyOrPath);

    // Async load status (0.0 -> 1.0) and main-thread frame boundary pump.
    ENGINE_API static bool IsLoading();
    ENGINE_API static float GetProgress();
    ENGINE_API static bool Pump();

    // Old-to-new ID map for DontDestroyOnLoad objects from the most recent scene transition.
    ENGINE_API static const std::unordered_map<uint32_t, uint32_t>& LastPersistentIdMap();
};
