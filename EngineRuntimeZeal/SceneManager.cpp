#include "SceneManager.h"
#include "Debug.h"

#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

Scene* g_activeScene = nullptr;
std::filesystem::path g_projectRoot;
SceneLoadedCallback g_onSceneLoaded = nullptr;
void* g_callbackUserData = nullptr;
std::string g_activeSceneName;

std::future<Scene> g_pendingLoad;
std::string g_pendingSceneName;
std::atomic<float> g_progress{ 0.0f };
std::atomic<bool> g_loading{ false };

// Resolves a full path, relative path, or short name (e.g. "Level2" -> Assets/Scenes/Level2.zealscene).
std::filesystem::path ResolveScenePath(const char* sceneKeyOrPath)
{
    if (sceneKeyOrPath == nullptr || sceneKeyOrPath[0] == '\0')
    {
        return {};
    }

    const std::filesystem::path raw(sceneKeyOrPath);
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

// Replaces *g_activeScene with loadedScene while preserving DontDestroyOnLoad subtrees.
void ApplyLoadedScene(Scene&& loadedScene, const std::string& sceneName)
{
    if (g_activeScene == nullptr)
    {
        return;
    }

    // 1. Collect all DontDestroyOnLoad objects and their descendants from the current scene.
    std::vector<GameObject> persistent;
    std::unordered_set<uint32_t> collected;

    for (std::size_t i = 0; i < g_activeScene->objects.size(); i++)
    {
        const GameObject& obj = g_activeScene->objects[i];
        if (obj.dontDestroyOnLoad && collected.insert(obj.id).second)
        {
            persistent.push_back(obj);
        }
    }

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
    for (std::size_t i = 0; i < persistent.size(); i++)
    {
        GameObject copy = std::move(persistent[i]);
        const uint32_t oldId = copy.id;
        copy.id = 0;

        const auto parentIt = idMap.find(copy.parent);
        copy.parent = (parentIt != idMap.end()) ? parentIt->second : 0;

        const uint32_t newId = g_activeScene->Add(std::move(copy));
        idMap[oldId] = newId;
    }

    g_activeSceneName = sceneName;
    g_progress.store(1.0f);
    g_loading.store(false);

    if (g_onSceneLoaded != nullptr)
    {
        g_onSceneLoaded(g_callbackUserData);
    }
}

} // namespace

void SceneManager::Bind(Scene* activeScene,
                        const std::filesystem::path& projectRoot,
                        SceneLoadedCallback onSceneLoaded,
                        void* userData)
{
    Unbind();
    g_activeScene = activeScene;
    g_projectRoot = projectRoot;
    g_onSceneLoaded = onSceneLoaded;
    g_callbackUserData = userData;
}

void SceneManager::Unbind()
{
    if (g_pendingLoad.valid())
    {
        try
        {
            g_pendingLoad.get();
        }
        catch (...)
        {
        }
    }

    g_activeScene = nullptr;
    g_projectRoot.clear();
    g_onSceneLoaded = nullptr;
    g_callbackUserData = nullptr;
    g_activeSceneName.clear();
    g_pendingSceneName.clear();
    g_progress.store(0.0f);
    g_loading.store(false);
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
        Debug::LogError(("SceneManager::LoadScene: scene not found: " + resolved.string()).c_str());
        return false;
    }

    try
    {
        g_loading.store(true);
        g_progress.store(0.5f);
        Scene loaded = Scene::Load(resolved);
        ApplyLoadedScene(std::move(loaded), resolved.stem().string());
        return true;
    }
    catch (const std::exception& e)
    {
        g_loading.store(false);
        g_progress.store(0.0f);
        Debug::LogError((std::string("SceneManager::LoadScene error: ") + e.what()).c_str());
        return false;
    }
}

bool SceneManager::LoadSceneAsync(const char* sceneKeyOrPath)
{
    if (g_activeScene == nullptr)
    {
        Debug::LogError("SceneManager::LoadSceneAsync failed: no active scene bound.");
        return false;
    }
    if (g_loading.load())
    {
        Debug::LogWarning("SceneManager::LoadSceneAsync ignored: another scene is already loading.");
        return false;
    }

    const std::filesystem::path resolved = ResolveScenePath(sceneKeyOrPath);
    if (!std::filesystem::is_regular_file(resolved))
    {
        Debug::LogError(("SceneManager::LoadSceneAsync: scene not found: " + resolved.string()).c_str());
        return false;
    }

    g_pendingSceneName = resolved.stem().string();
    g_loading.store(true);
    g_progress.store(0.15f);

    // Parse the scene file on a background thread so the main loop never freezes.
    g_pendingLoad = std::async(std::launch::async, [resolved]() -> Scene {
        g_progress.store(0.5f);
        Scene loaded = Scene::Load(resolved);
        g_progress.store(0.9f);
        return loaded;
    });

    return true;
}

bool SceneManager::IsLoading()
{
    return g_loading.load();
}

float SceneManager::GetProgress()
{
    return g_progress.load();
}

bool SceneManager::Pump()
{
    if (!g_pendingLoad.valid())
    {
        return false;
    }

    if (g_pendingLoad.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
    {
        return false;
    }

    try
    {
        Scene loaded = g_pendingLoad.get();
        ApplyLoadedScene(std::move(loaded), g_pendingSceneName);
        g_pendingSceneName.clear();
        return true;
    }
    catch (const std::exception& e)
    {
        g_loading.store(false);
        g_progress.store(0.0f);
        g_pendingSceneName.clear();
        Debug::LogError((std::string("SceneManager::LoadSceneAsync error: ") + e.what()).c_str());
        return false;
    }
}
