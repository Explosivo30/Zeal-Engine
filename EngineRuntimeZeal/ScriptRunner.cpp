#include "ZealConstants.h"
#include "ScriptRunner.h"
#include "ZealTime.h"

#include <algorithm>

namespace {

static ScriptRunner* activeRunner = nullptr;

struct ScopedActiveRunner
{
	ScriptRunner* previous;
	explicit ScopedActiveRunner(ScriptRunner* current) : previous(activeRunner)
	{
		activeRunner = current;
	}
	~ScopedActiveRunner()
	{
		activeRunner = previous;
	}
	ScopedActiveRunner(const ScopedActiveRunner&) = delete;
	ScopedActiveRunner& operator=(const ScopedActiveRunner&) = delete;
};

} // namespace

void ScriptRunner::Add(std::unique_ptr<Component> component)
{
	if (component == nullptr) return;

	ScriptEntry entry;
	entry.component = std::move(component);
	entries.push_back(std::move(entry));
}

void ScriptRunner::Step(float deltaTime)
{
	const ScopedActiveRunner activeScope(this);
	const uint64_t stepGen = generation;

	SyncActiveStates(stepGen);
	if (generation != stepGen) return;

	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && !entries[i].started)
		{
			if (!entries[i].component->IsEnabled() ||
				!entries[i].component->GetGameObject().IsActiveInHierarchy())
			{
				continue;
			}
			entries[i].started = true;
			entries[i].component->Start();
			if (generation != stepGen) return;
		}
	}

	const float fixedStep = Time::FixedDeltaTime();
	if (fixedStep > 0.0f && deltaTime > 0.0f)
	{
		fixedAccumulator += deltaTime;
		int steps = 0;
		while (fixedAccumulator >= fixedStep && steps < ZealConstants::Time::MaxStepsPerFrame)
		{
			for (std::size_t i = 0; i < entries.size(); i++)
			{
				if (entries[i].enabled && entries[i].started)
				{
					if (!entries[i].component->IsEnabled() ||
						!entries[i].component->GetGameObject().IsActiveInHierarchy())
					{
						continue;
					}
					entries[i].component->FixedUpdate(fixedStep);
					if (generation != stepGen) return;
				}
			}
			fixedAccumulator -= fixedStep;
			steps++;
		}
		if (fixedAccumulator > fixedStep)
		{
			fixedAccumulator = fixedStep;
		}
	}

	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && entries[i].started)
		{
			if (!entries[i].component->IsEnabled() ||
				!entries[i].component->GetGameObject().IsActiveInHierarchy())
			{
				continue;
			}
			entries[i].component->Update(deltaTime);
			if (generation != stepGen) return;
		}
	}

	SyncActiveStates(stepGen);
	if (generation != stepGen) return;

	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && entries[i].started)
		{
			if (!entries[i].component->IsEnabled() ||
				!entries[i].component->GetGameObject().IsActiveInHierarchy())
			{
				continue;
			}
			entries[i].component->LateUpdate(deltaTime);
			if (generation != stepGen) return;
		}
	}

	// Remove scripts of GameObjects that were destroyed during this frame
	std::size_t i = 0;
	while (i < entries.size())
	{
		if (!entries[i].component->GetGameObject().IsValid())
		{
			if (entries[i].enabled)
			{
				entries[i].enabled = false;
				entries[i].component->OnDisable();
				if (generation != stepGen) return;
			}
			if (entries[i].awaken)
			{
				entries[i].component->OnDestroy();
				if (generation != stepGen) return;
			}
			entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
		}
		else
		{
			i++;
		}
	}
}

void ScriptRunner::Clear()
{
	++generation;
	const ScopedActiveRunner activeScope(this);

	// Move entries out before invoking OnDisable/OnDestroy so re-entrant Clear/Add cannot corrupt iteration.
	std::vector<ScriptEntry> oldEntries;
	oldEntries.swap(entries);
	fixedAccumulator = 0.0f;

	for (std::size_t i = 0; i < oldEntries.size(); i++)
	{
		if (oldEntries[i].enabled)
		{
			oldEntries[i].enabled = false;
			oldEntries[i].component->OnDisable();
		}
		if (oldEntries[i].awaken)
		{
			oldEntries[i].component->OnDestroy();
		}
	}
}

std::unordered_set<uint32_t> ScriptRunner::RetainPersistent(
	const std::unordered_map<uint32_t, uint32_t>& oldToNewIdMap)
{
	if (oldToNewIdMap.empty())
	{
		Clear();
		return {};
	}

	++generation;
	const ScopedActiveRunner activeScope(this);

	std::vector<ScriptEntry> allEntries;
	allEntries.swap(entries);
	fixedAccumulator = 0.0f;

	std::vector<ScriptEntry> toDestroy;
	std::unordered_set<uint32_t> retainedObjectIds;
	for (std::size_t i = 0; i < allEntries.size(); i++)
	{
		const uint32_t oldId = allEntries[i].component->GetGameObject().Id();
		const auto it = oldToNewIdMap.find(oldId);
		if (it != oldToNewIdMap.end())
		{
			allEntries[i].component->RemapOwnerId(it->second);
			retainedObjectIds.insert(it->second);
			entries.push_back(std::move(allEntries[i]));
		}
		else
		{
			toDestroy.push_back(std::move(allEntries[i]));
		}
	}

	for (std::size_t i = 0; i < toDestroy.size(); i++)
	{
		if (toDestroy[i].enabled)
		{
			toDestroy[i].enabled = false;
			toDestroy[i].component->OnDisable();
		}
		if (toDestroy[i].awaken)
		{
			toDestroy[i].component->OnDestroy();
		}
	}
	return retainedObjectIds;
}

void ScriptRunner::SetInstantiateHandler(ScriptInstantiateCallback callback, void* userData)
{
	instantiateFn = callback;
	instantiateUserData = userData;
}

void ScriptRunner::InstantiateObjectScripts(Scene& scene, uint32_t objectId)
{
	if (instantiateFn != nullptr)
	{
		instantiateFn(scene, objectId, *this, instantiateUserData);
	}
}

std::vector<Component*> ScriptRunner::GetComponents(uint32_t objectId) const
{
	std::vector<Component*> result;
	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].component->GetGameObject().Id() == objectId)
		{
			result.push_back(entries[i].component.get());
		}
	}
	return result;
}

uint64_t ScriptRunner::Generation() const
{
	return generation;
}

ENGINE_API void ScriptRunner::SetActive(ScriptRunner* runner)
{
	activeRunner = runner;
}

ENGINE_API ScriptRunner* ScriptRunner::Active()
{
	return activeRunner;
}

void ScriptRunner::SyncActiveStates(uint64_t expectedGen)
{
	for (std::size_t i = 0; i < entries.size(); i++)
	{
		const bool activeNow = entries[i].component->IsEnabled() &&
			entries[i].component->GetGameObject().IsActiveInHierarchy();

		if (activeNow && !entries[i].awaken)
		{
			entries[i].awaken = true;
			entries[i].component->Awake();
			if (generation != expectedGen) return;
		}

		if (activeNow && !entries[i].enabled)
		{
			entries[i].enabled = true;
			entries[i].component->OnEnable();
			if (generation != expectedGen) return;
		}

		if (!activeNow && entries[i].enabled)
		{
			entries[i].enabled = false;
			entries[i].component->OnDisable();
			if (generation != expectedGen) return;
		}
	}
}
