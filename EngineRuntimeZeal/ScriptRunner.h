#pragma once

#include "Component.h"
#include "EngineExport.h"
#include <cstdint>
#include<memory>
#include <vector>

class ScriptRunner
{
public:
	ENGINE_API void Add(std::unique_ptr<Component> component);
	ENGINE_API void Step(float deltaTime);
	ENGINE_API void Clear();
	ENGINE_API std::vector<Component*> GetComponents(uint32_t objectId) const;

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

	void SyncActiveStates();

	std::vector<ScriptEntry> entries;
	float fixedAccumulator = 0.0f;
};