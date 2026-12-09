#include "ScriptRunner.h"
#include "ZealTime.h"

static ScriptRunner* activeRunner = nullptr;

void ScriptRunner::Add(std::unique_ptr<Component> component)
{
	if (component == nullptr) return;

	ScriptEntry entry;

	entry.component = std::move(component);
	entries.push_back(std::move(entry));

}

void ScriptRunner::Step(float deltaTime)
{
	ScriptRunner* previus = activeRunner;
	activeRunner = this;

	SyncActiveStates();
	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && !entries[i].started)
		{
			entries[i].started = true;
			entries[i].component->Start();
		}
	}

	const float fixedStep = Time::FixedDeltaTime();
	if (fixedStep > 0.0f && deltaTime > 0.0f)
	{
		fixedAccumulator += deltaTime;
		int steps = 0;
		while (fixedAccumulator >= fixedStep && steps < 8)
		{
			for (std::size_t i = 0; i < entries.size(); i++)
			{
				if (entries[i].enabled && entries[i].started)
				{
					entries[i].component->FixedUpdate(fixedStep);
				}
			}
			fixedAccumulator -= fixedStep;
			steps++;
		}
	}

	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && entries[i].started)
		{
			entries[i].component->Update(deltaTime);
		}
	}

	SyncActiveStates();
	for (std::size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].enabled && entries[i].started)
		{
			entries[i].component->LateUpdate(deltaTime);
		}
	}

	// Remove scripts of GameObjects that destroyed during this fram
	std::size_t i = 0;
	while (i < entries.size())
	{
		// If the GameObject no longer exists in the scene
		if (!entries[i].component->GetGameObject().IsValid())
		{
			// Notify the script with OnDisable and OnDestroy before removing it
			if (entries[i].enabled)
			{
				entries[i].enabled = false;
				entries[i].component->OnDisable();
			}
			if (entries[i].awaken)
			{
				entries[i].component->OnDestroy();
			}

			// Erase element at index i: begin() is index 0, + i moves the iterator to slot i
			entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
			//Do not increment i we put next element into this slot
		}
		else
		{
			// Object is still alive, move to the next entry
			i++;
		}
	}
	activeRunner = previus;
}

void ScriptRunner::Clear()
{
	for (std::size_t i = 0; i < entries.size(); i++)
	{

		if (entries[i].enabled)
		{
			entries[i].enabled = false;
			entries[i].component->OnDisable();
		}

		if (entries[i].awaken)
		{
			entries[i].component->OnDestroy();
		}
	}
		entries.clear();
		fixedAccumulator = 0.0f;
	
}

std::vector<Component*> ScriptRunner::GetComponents(uint32_t objectId) const
{
	std::vector<Component*> result;
	for (size_t i = 0; i < entries.size(); i++)
	{
		if (entries[i].component->GetGameObject().Id() == objectId) 
		{
			result.push_back(entries[i].component.get());
			
		}
	}
	return result;
}

ENGINE_API void ScriptRunner::SetActive(ScriptRunner* runner)
{
	activeRunner = runner;
}

ENGINE_API ScriptRunner* ScriptRunner::Active()
{
	return activeRunner;
}

void ScriptRunner::SyncActiveStates()
{
	for (std::size_t i = 0; i < entries.size(); i++)
	{
		const bool activeNow = entries[i].component->IsEnabled() &&
			entries[i].component->GetGameObject().IsActiveInHierarchy();

		if (activeNow && !entries[i].awaken)
		{
			entries[i].awaken = true;
			entries[i].component->Awake();
		}

		if (activeNow && !entries[i].enabled)
		{
			entries[i].enabled = true;
			entries[i].component->OnEnable();
		}

		if (!activeNow && entries[i].enabled)
		{
			entries[i].enabled = false;
			entries[i].component->OnDisable();
		}
	}

	
}