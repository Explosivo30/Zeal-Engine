#pragma once

#include "Component.h"
#include "EngineExport.h"
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Scene;
class ScriptRunner;

using ScriptInstantiateCallback = void(*)(Scene& scene, uint32_t objectId, ScriptRunner& runner, void* userData);

class ScriptRunner
{
public:
	ENGINE_API void Add(std::unique_ptr<Component> component);
	ENGINE_API void Step(float deltaTime);
	ENGINE_API void Clear();
	ENGINE_API std::unordered_set<uint32_t> RetainPersistent(
		const std::unordered_map<uint32_t, uint32_t>& oldToNewIdMap);
	ENGINE_API void SetInstantiateHandler(ScriptInstantiateCallback callback, void* userData = nullptr);
	ENGINE_API void InstantiateObjectScripts(Scene& scene, uint32_t objectId);
	ENGINE_API std::vector<Component*> GetComponents(uint32_t objectId) const;
	ENGINE_API uint64_t Generation() const;

	ENGINE_API static void SetActive(ScriptRunner* runner);
	ENGINE_API static ScriptRunner* Active();

private:
	struct ScriptEntry
	{
		std::unique_ptr<Component> component;
		bool awaken = false;
		bool enabled = false;
		bool started = false;
	};

	void SyncActiveStates(uint64_t expectedGen);

	std::vector<ScriptEntry> entries;
	float fixedAccumulator = 0.0f;
	uint64_t generation = 0;
	ScriptInstantiateCallback instantiateFn = nullptr;
	void* instantiateUserData = nullptr;
};
