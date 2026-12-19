#pragma once

#include <functional>
#include <string>
#include <vector>

// Single registered editor action used by menus, shortcuts, tooltips, and the Ctrl+K Command Palette
struct EditorAction {
    std::string id;
    std::string labelEn;
    std::string labelEs;
    std::string category;
    std::string shortcut;
    std::function<bool()> canRun;
    std::function<void()> run;
};

// Central action registry with zero UI dependency so it can be unit-tested headlessly
class ActionRegistry {
public:
    void Register(EditorAction action);
    void Clear() { actions.clear(); }

    const EditorAction* Find(const std::string& id) const;
    bool CanRun(const std::string& id) const;
    bool Trigger(const std::string& id) const;

    std::vector<const EditorAction*> Search(const std::string& query, bool spanish = false) const;
    const std::vector<EditorAction>& All() const { return actions; }

private:
    std::vector<EditorAction> actions;
};
