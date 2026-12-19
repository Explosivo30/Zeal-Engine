#include "ActionRegistry.h"

#include <cctype>
#include <utility>

namespace {

std::string LowerAscii(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

} // namespace

void ActionRegistry::Register(EditorAction action) {
    if (action.id.empty()) {
        return;
    }
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (actions[i].id == action.id) {
            actions[i] = std::move(action);
            return;
        }
    }
    actions.push_back(std::move(action));
}

const EditorAction* ActionRegistry::Find(const std::string& id) const {
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (actions[i].id == id) {
            return &actions[i];
        }
    }
    return nullptr;
}

bool ActionRegistry::CanRun(const std::string& id) const {
    const EditorAction* action = Find(id);
    if (action == nullptr || !action->run) {
        return false;
    }
    if (action->canRun && !action->canRun()) {
        return false;
    }
    return true;
}

bool ActionRegistry::Trigger(const std::string& id) const {
    const EditorAction* action = Find(id);
    if (action == nullptr || !action->run) {
        return false;
    }
    if (action->canRun && !action->canRun()) {
        return false;
    }
    action->run();
    return true;
}

std::vector<const EditorAction*> ActionRegistry::Search(const std::string& query, bool spanish) const {
    const std::string needle = LowerAscii(query);
    std::vector<const EditorAction*> matches;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const EditorAction& act = actions[i];
        if (needle.empty()) {
            matches.push_back(&act);
            continue;
        }
        const std::string& primaryLabel = (spanish && !act.labelEs.empty()) ? act.labelEs : act.labelEn;
        const std::string haystack =
            LowerAscii(primaryLabel + " " + act.labelEn + " " + act.category + " " + act.id + " " + act.shortcut);
        if (haystack.find(needle) != std::string::npos) {
            matches.push_back(&act);
        }
    }
    return matches;
}
