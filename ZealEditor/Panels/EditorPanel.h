#pragma once

#include <memory>
#include <string>

class Editor;

// Base interface for any dockable editor window/panel (register via Editor::RegisterPanel)
class EditorPanel
{
public:
    virtual ~EditorPanel() = default;

    virtual const char* Id() const = 0;
    virtual const char* Name() const = 0;
    virtual const char* Category() const { return "Panels"; }
    virtual bool DisableDuringPlay() const { return false; }
    virtual bool CanClose() const { return true; }
    virtual bool PrepareClose(Editor&) { return true; }

    virtual void Draw(Editor& editor, float dt) = 0;
    virtual void Shortcuts(Editor& editor) { (void)editor; }

    bool open = true;
};

// Built-in panel factory helpers
std::unique_ptr<EditorPanel> CreateHierarchyPanel();
std::unique_ptr<EditorPanel> CreateInspectorPanel();
std::unique_ptr<EditorPanel> CreateSceneSettingsPanel();
std::unique_ptr<EditorPanel> CreateProjectPanel();
std::unique_ptr<EditorPanel> CreateConsolePanel();
std::unique_ptr<EditorPanel> CreateViewportPanel();
std::unique_ptr<EditorPanel> CreateHistoryPanel();
std::unique_ptr<EditorPanel> CreateAnimationPanel();
std::unique_ptr<EditorPanel> CreateProfilerPanel();
