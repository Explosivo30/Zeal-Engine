#pragma once
#include <imgui.h>
#include <algorithm>

// Modern, ergonomic UI skin for Zeal Engine.
// Clean rounded rectangles, subtle borders, and precise typography.
namespace RebelUI {
enum class Kind { Primary, Secondary, Utility, Destructive, Icon, Toggle };
struct State { bool hovered=false,pressed=false,focused=false,selected=false,disabled=false; };

inline void Surface(ImDrawList& draw, ImVec2 p, ImVec2 size, const char* label, Kind kind, State state) {
    const bool primary = (kind == Kind::Primary);
    const bool danger = (kind == Kind::Destructive);
    const bool isToggle = (kind == Kind::Toggle);
    const bool selected = state.selected || (isToggle && state.selected);

    const float inset = state.pressed ? 1.0f : 0.0f;
    p.x += inset; p.y += inset; size.x -= 2.0f * inset; size.y -= 2.0f * inset;
    const float x = p.x, y = p.y, w = size.x, h = size.y;
    const float rounding = std::min(4.0f, h * 0.5f);

    const auto toU32 = [](ImVec4 c) { return ImGui::GetColorU32(c); };
    const ImVec4 signal{.82f, .10f, .19f, 1.0f};      // PersonaRed
    const ImVec4 haloCyan{.40f, .85f, .96f, 1.0f};    // HaloCyan

    ImVec4 fill{.12f, .13f, .16f, 1.0f};
    ImVec4 border{.22f, .24f, .29f, 1.0f};
    ImVec4 textColor{.92f, .93f, .94f, 1.0f};

    if (primary) {
        fill = state.hovered ? ImVec4{.90f, .13f, .23f, 1.0f} :
               state.pressed ? ImVec4{.68f, .07f, .15f, 1.0f} : signal;
        border = ImVec4{.95f, .25f, .34f, .8f};
        textColor = ImVec4{1.0f, 1.0f, 1.0f, 1.0f};
    } else if (danger) {
        fill = state.hovered ? ImVec4{.32f, .08f, .12f, 1.0f} :
               state.pressed ? ImVec4{.18f, .05f, .07f, 1.0f} : ImVec4{.22f, .06f, .09f, .9f};
        border = state.hovered ? ImVec4{.75f, .18f, .24f, 1.0f} : ImVec4{.55f, .12f, .18f, .8f};
        textColor = ImVec4{.98f, .78f, .80f, 1.0f};
    } else if (selected) {
        fill = state.hovered ? ImVec4{.30f, .08f, .12f, 1.0f} : ImVec4{.24f, .06f, .09f, 1.0f};
        border = signal;
        textColor = ImVec4{1.0f, 1.0f, 1.0f, 1.0f};
    } else if (kind == Kind::Utility) {
        fill = state.hovered ? ImVec4{.18f, .19f, .23f, .85f} :
               state.pressed ? ImVec4{.09f, .10f, .12f, .9f} : ImVec4{.10f, .11f, .13f, .45f};
        border = state.hovered ? ImVec4{.30f, .33f, .40f, .8f} : ImVec4{.18f, .19f, .23f, .5f};
        textColor = state.hovered ? ImVec4{1.0f, 1.0f, 1.0f, 1.0f} : ImVec4{.80f, .82f, .86f, 1.0f};
    } else { // Secondary / default
        if (state.hovered) {
            fill = ImVec4{.17f, .18f, .22f, 1.0f};
            border = ImVec4{.34f, .37f, .44f, 1.0f};
        } else if (state.pressed) {
            fill = ImVec4{.09f, .10f, .12f, 1.0f};
            border = ImVec4{.20f, .22f, .26f, 1.0f};
        }
    }

    if (state.disabled) {
        fill.w *= .5f;
        border.w *= .4f;
        textColor.w *= .45f;
    }

    // Modern flat filled rounded rect + 1px border outline
    draw.AddRectFilled({x, y}, {x + w, y + h}, toU32(fill), rounding);
    draw.AddRect({x, y}, {x + w, y + h}, toU32(border), rounding, 0, 1.0f);

    // Subtle bottom accent indicator for active toggle buttons
    if (selected && !primary) {
        draw.AddRectFilled({x + 3.0f, y + h - 2.0f}, {x + w - 3.0f, y + h}, toU32(signal), 1.0f);
    }

    // Clean focus ring
    if (state.focused && !state.disabled) {
        draw.AddRect({x - 1.0f, y - 1.0f}, {x + w + 1.0f, y + h + 1.0f}, toU32(haloCyan), rounding + 1.0f, 0, 1.0f);
    }

    // Centered label rendering
    if (label && *label) {
        const char* end = label;
        while (*end && !(end[0] == '#' && end[1] == '#')) ++end;
        const ImVec2 text = ImGui::CalcTextSize(label, end);
        const ImVec2 at{x + (w - text.x) * .5f, y + (h - text.y) * .5f + (state.pressed ? 1.0f : 0.0f)};
        const ImVec4 clip{x + 2.0f, y, x + w - 2.0f, y + h};
        draw.AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, toU32(textColor), label, end, 0, &clip);
    }
}

inline bool Button(const char* label, ImVec2 size = {}, Kind kind = Kind::Secondary, bool selected = false) {
    const auto p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_Text, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor, {0, 0, 0, 0});
    const bool result = ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    const auto max = ImGui::GetItemRectMax();
    State state{ImGui::IsItemHovered(), ImGui::IsItemActive(), ImGui::IsItemFocused(), selected,
                (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0};
    Surface(*ImGui::GetWindowDrawList(), p, {max.x - p.x, max.y - p.y}, label, kind, state);
    return result;
}

inline bool SmallButton(const char* label) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {ImGui::GetStyle().FramePadding.x, 2.0f});
    const bool result = Button(label, {}, Kind::Utility);
    ImGui::PopStyleVar();
    return result;
}

} // namespace RebelUI
