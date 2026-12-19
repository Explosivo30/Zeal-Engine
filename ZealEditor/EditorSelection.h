#pragma once

#include "../EngineRuntimeZeal/Scene.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Shared editor selection state for Hierarchy, Viewport, Inspector and Collab
class SelectionService {
public:
    using ChangedCallback = std::function<void(uint32_t activeId)>;

    void SelectSingle(uint32_t id);
    void Toggle(uint32_t id);
    void Add(uint32_t id);
    void Remove(uint32_t id);
    void SetSelection(const std::vector<uint32_t>& ids, uint32_t preferredActive = 0);
    void Clear();

    bool Contains(uint32_t id) const;
    uint32_t Active() const { return activeId; }
    const std::vector<uint32_t>& Ids() const { return selectedIds; }
    bool Empty() const { return selectedIds.empty(); }
    std::size_t Count() const { return selectedIds.size(); }

    // Removes IDs that no longer exist in the scene and keeps activeId valid
    void PruneInvalid(const Scene& scene);
    std::vector<uint32_t> ValidIds(const Scene& scene) const;

    std::size_t Subscribe(ChangedCallback callback);

private:
    void NotifyChanged();

    std::vector<uint32_t> selectedIds;
    uint32_t activeId = 0;
    std::vector<ChangedCallback> listeners;
};
