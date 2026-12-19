#pragma once

#include "../RebelUI.h"

#include <imgui.h>

#include <cctype>
#include <cstring>
#include <stdexcept>
#include <string>

namespace ZealEditorUtil
{
    inline std::string SafeName(const char* name)
    {
        std::string result;
        for (const unsigned char c : std::string(name))
        {
            if (std::isalnum(c) || c == '_' || c == '-' || c == ' ')
                result += static_cast<char>(c);
        }
        while (!result.empty() && result.back() == ' ')
            result.pop_back();
        if (result.empty() || result.size() > 100)
            throw std::runtime_error("Enter a valid name.");
        return result;
    }

    inline bool Contains(std::string text, std::string term)
    {
        for (char& c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (char& c : term)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text.find(term) != std::string::npos;
    }

    inline ImFont* DisplayFont()
    {
        const ImVector<ImFont*>& fonts = ImGui::GetIO().Fonts->Fonts;
        for (int i = 0; i < fonts.Size; ++i)
        {
            if (std::strcmp(fonts[i]->GetDebugName(), "EditorDisplay") == 0)
                return fonts[i];
        }
        return ImGui::GetFont();
    }

    inline ImFont* BoldFont()
    {
        const ImVector<ImFont*>& fonts = ImGui::GetIO().Fonts->Fonts;
        for (int i = 0; i < fonts.Size; ++i)
        {
            if (std::strcmp(fonts[i]->GetDebugName(), "EditorBold") == 0)
                return fonts[i];
        }
        return ImGui::GetFont();
    }

    inline void SectionLabel(const char* index, const char* title)
    {
        const ZealUI::ThemePalette pal = ZealUI::BuildPalette();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(p, { p.x + 3.0f, p.y + 20.0f }, ImGui::GetColorU32(pal.accent), 1.5f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
        ImGui::TextColored(pal.accentHover, "%s", index);
        ImGui::SameLine();
        ImGui::PushFont(DisplayFont());
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        ImGui::Spacing();
    }

    inline bool ToolChoice(const char* label, bool active, float width)
    {
        return RebelUI::Button(label, { width, 26.0f }, RebelUI::Kind::Toggle, active);
    }
}
