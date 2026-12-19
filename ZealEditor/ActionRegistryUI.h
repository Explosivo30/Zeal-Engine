#pragma once

#include "ActionRegistry.h"

#include <cstddef>
#include <string>

namespace ActionRegistryUI {

// Renders a localized ImGui::MenuItem driven by a registered action
bool MenuItem(const ActionRegistry& registry, const std::string& id, const char* labelOverride = nullptr);

// Dispatches keyboard shortcuts for all registered actions
void ProcessShortcuts(const ActionRegistry& registry, bool blocked);

// Draws the centered Ctrl+K searchable Command Palette modal
void DrawCommandPalette(const ActionRegistry& registry, bool& open, char* queryBuf, std::size_t queryBufSize);

} // namespace ActionRegistryUI
