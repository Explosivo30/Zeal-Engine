#pragma once

#include "../EngineRuntimeZeal/ZealConstants.h"
#include "EditorPreferences.h"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <vector>

enum class ToastKind { Info, Success, Warning, Error };

// Lightweight, non-blocking bottom-right toast notification overlay
class ToastManager {
public:
    void Push(const std::string& message, ToastKind kind = ToastKind::Info, float durationSeconds = 3.0f) {
        if (message.empty()) {
            return;
        }
        // Collapse consecutive identical toast messages by refreshing timer
        if (!items.empty() && items.back().text == message && items.back().kind == kind) {
            items.back().remaining = durationSeconds;
            items.back().duration = durationSeconds;
            return;
        }
        items.push_back({message, kind, durationSeconds, durationSeconds});
        if (items.size() > 5) {
            items.erase(items.begin());
        }
    }

    void UpdateAndDraw(float dt) {
        if (items.empty()) {
            return;
        }
        for (std::size_t i = 0; i < items.size();) {
            items[i].remaining -= dt;
            if (items[i].remaining <= 0.0f) {
                items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
        if (items.empty()) {
            return;
        }

        const ZealUI::ThemePalette pal = ZealUI::BuildPalette();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const float padX = 14.0f;
        const float padY = 8.0f;
        const float gap = 8.0f;
        float bottomY = vp->WorkPos.y + vp->WorkSize.y - 36.0f;

        for (std::size_t i = items.size(); i > 0; --i) {
            const Entry& e = items[i - 1];
            const float fadeIn = std::clamp((e.duration - e.remaining) / 0.15f, 0.0f, 1.0f);
            const float fadeOut = std::clamp(e.remaining / 0.45f, 0.0f, 1.0f);
            const float alpha = std::min(fadeIn, fadeOut);

            ImVec4 accent = pal.infoBlue;
            if (e.kind == ToastKind::Success) accent = pal.playGreen;
            else if (e.kind == ToastKind::Warning) accent = pal.warnAmber;
            else if (e.kind == ToastKind::Error) accent = pal.accent;

            const ImVec2 textSz = ImGui::CalcTextSize(e.text.c_str(), nullptr, false, 340.0f);
            const float boxW = std::min(380.0f, textSz.x + padX * 2.0f + 8.0f);
            const float boxH = textSz.y + padY * 2.0f;
            const ImVec2 boxMax{vp->WorkPos.x + vp->WorkSize.x - 16.0f, bottomY};
            const ImVec2 boxMin{boxMax.x - boxW, boxMax.y - boxH};

            const ImU32 bgCol = IM_COL32(static_cast<int>(pal.bgCard.x * 255.0f),
                                         static_cast<int>(pal.bgCard.y * 255.0f),
                                         static_cast<int>(pal.bgCard.z * 255.0f),
                                         static_cast<int>(238.0f * alpha));
            const ImU32 borderCol = IM_COL32(static_cast<int>(accent.x * 255.0f),
                                             static_cast<int>(accent.y * 255.0f),
                                             static_cast<int>(accent.z * 255.0f),
                                             static_cast<int>(210.0f * alpha));
            const ImU32 textCol = IM_COL32(242, 245, 250, static_cast<int>(255.0f * alpha));

            dl->AddRectFilled(boxMin, boxMax, bgCol, pal.rounding + 1.0f);
            dl->AddRectFilled(boxMin, {boxMin.x + 4.0f, boxMax.y}, borderCol, 2.0f);
            dl->AddRect(boxMin, boxMax, borderCol, pal.rounding + 1.0f, 0, 1.0f);
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {boxMin.x + padX + 4.0f, boxMin.y + padY}, textCol,
                        e.text.c_str(), nullptr, 340.0f);

            bottomY = boxMin.y - gap;
        }
    }

private:
    struct Entry {
        std::string text;
        ToastKind kind = ToastKind::Info;
        float remaining = ZealConstants::Editor::ToastSeconds;
        float duration = ZealConstants::Editor::ToastSeconds;
    };

    std::vector<Entry> items;
};
