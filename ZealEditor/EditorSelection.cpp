#include "EditorSelection.h"

#include <algorithm>

void SelectionService::SelectSingle(uint32_t id) {
    if (id == 0) {
        Clear();
        return;
    }
    if (selectedIds.size() == 1 && selectedIds[0] == id && activeId == id) {
        return;
    }
    selectedIds.clear();
    selectedIds.push_back(id);
    activeId = id;
    NotifyChanged();
}

void SelectionService::Toggle(uint32_t id) {
    if (id == 0) {
        return;
    }
    const std::vector<uint32_t>::iterator it = std::find(selectedIds.begin(), selectedIds.end(), id);
    if (it != selectedIds.end()) {
        selectedIds.erase(it);
        if (activeId == id) {
            activeId = selectedIds.empty() ? 0u : selectedIds.back();
        }
    } else {
        selectedIds.push_back(id);
        activeId = id;
    }
    NotifyChanged();
}

void SelectionService::Add(uint32_t id) {
    if (id == 0) {
        return;
    }
    const bool alreadyPresent = std::find(selectedIds.begin(), selectedIds.end(), id) != selectedIds.end();
    if (!alreadyPresent) {
        selectedIds.push_back(id);
    }
    if (!alreadyPresent || activeId != id) {
        activeId = id;
        NotifyChanged();
    }
}

void SelectionService::Remove(uint32_t id) {
    if (id == 0) {
        return;
    }
    const std::vector<uint32_t>::iterator it = std::find(selectedIds.begin(), selectedIds.end(), id);
    if (it == selectedIds.end()) {
        return;
    }
    selectedIds.erase(it);
    if (activeId == id) {
        activeId = selectedIds.empty() ? 0u : selectedIds.back();
    }
    NotifyChanged();
}

void SelectionService::SetSelection(const std::vector<uint32_t>& ids, uint32_t preferredActive) {
    std::vector<uint32_t> cleaned;
    cleaned.reserve(ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const uint32_t id = ids[i];
        if (id != 0 && std::find(cleaned.begin(), cleaned.end(), id) == cleaned.end()) {
            cleaned.push_back(id);
        }
    }

    uint32_t nextActive = 0;
    if (preferredActive != 0 && std::find(cleaned.begin(), cleaned.end(), preferredActive) != cleaned.end()) {
        nextActive = preferredActive;
    } else if (!cleaned.empty()) {
        nextActive = cleaned.back();
    }

    if (cleaned == selectedIds && nextActive == activeId) {
        return;
    }
    selectedIds = std::move(cleaned);
    activeId = nextActive;
    NotifyChanged();
}

void SelectionService::Clear() {
    if (selectedIds.empty() && activeId == 0) {
        return;
    }
    selectedIds.clear();
    activeId = 0;
    NotifyChanged();
}

bool SelectionService::Contains(uint32_t id) const {
    if (id == 0) {
        return false;
    }
    if (activeId == id) {
        return true;
    }
    return std::find(selectedIds.begin(), selectedIds.end(), id) != selectedIds.end();
}

void SelectionService::PruneInvalid(const Scene& scene) {
    std::vector<uint32_t> valid = ValidIds(scene);
    const uint32_t preferred = (activeId != 0 && scene.Find(activeId) != nullptr) ? activeId : 0u;
    SetSelection(valid, preferred);
}

std::vector<uint32_t> SelectionService::ValidIds(const Scene& scene) const {
    std::vector<uint32_t> result;
    result.reserve(selectedIds.size());
    for (std::size_t i = 0; i < selectedIds.size(); ++i) {
        const uint32_t id = selectedIds[i];
        if (id != 0 && scene.Find(id) != nullptr && std::find(result.begin(), result.end(), id) == result.end()) {
            result.push_back(id);
        }
    }
    if (activeId != 0 && scene.Find(activeId) != nullptr &&
        std::find(result.begin(), result.end(), activeId) == result.end()) {
        result.push_back(activeId);
    }
    return result;
}

std::size_t SelectionService::Subscribe(ChangedCallback callback) {
    listeners.push_back(std::move(callback));
    return listeners.size() - 1;
}

void SelectionService::NotifyChanged() {
    for (std::size_t i = 0; i < listeners.size(); ++i) {
        if (listeners[i]) {
            listeners[i](activeId);
        }
    }
}
