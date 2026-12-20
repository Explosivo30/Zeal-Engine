#pragma once

#include <cstdint>

class ActionRegistry;
class Editor;

enum class UIWidgetPreset {
    Canvas,
    Panel,
    Image,
    Text,
    Button,
    Slider,
    Toggle,
    PauseMenuTemplate
};

// Registers Unity-style UI creation actions outside Editor.cpp to keep editor panels modular
void RegisterUIEditorActions(ActionRegistry& actions, Editor& editor);

// Creates a UI widget or preset hierarchy (auto-creating a Canvas if none is selected)
uint32_t CreateUIWidgetObject(Editor& editor, UIWidgetPreset preset, uint32_t preferredParent = 0);

// Draws the Hierarchy "UI >" creation submenu
void DrawUICreateSubmenu(Editor& editor, uint32_t parentId);
