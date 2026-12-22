#include "../EngineRuntimeZeal/ZealConstants.h"
#include "AssetField.h"
#include "EditorPreferences.h"
#include "RebelUI.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

std::string LowerAscii(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

bool ContainsCaseInsensitive(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    return LowerAscii(haystack).find(LowerAscii(needle)) != std::string::npos;
}

bool MatchesExtensionFilter(const std::string& key, const char* extensionFilter) {
    if (extensionFilter == nullptr || extensionFilter[0] == '\0') {
        return true;
    }
    const std::string ext = LowerAscii(std::filesystem::path(key).extension().string());
    if (ext.empty()) {
        return false;
    }
    std::string list = LowerAscii(extensionFilter);
    std::size_t start = 0;
    while (start < list.size()) {
        const std::size_t comma = list.find(',', start);
        const std::string token = (comma == std::string::npos) ? list.substr(start) : list.substr(start, comma - start);
        if (!token.empty() && token == ext) {
            return true;
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return false;
}

RebelUI::Icon IconForAssetKind(AssetKind kind) {
    switch (kind) {
    case AssetKind::Mesh:     return RebelUI::Icon::Cube;
    case AssetKind::Texture:  return RebelUI::Icon::Texture;
    case AssetKind::Material: return RebelUI::Icon::Mesh;
    case AssetKind::Prefab:   return RebelUI::Icon::Prefab;
    case AssetKind::Scene:    return RebelUI::Icon::Scene;
    case AssetKind::Script:   return RebelUI::Icon::Script;
    case AssetKind::Audio:    return RebelUI::Icon::Play;
    }
    return RebelUI::Icon::AllAssets;
}

ImU32 AccentForAssetKind(AssetKind kind) {
    switch (kind) {
    case AssetKind::Mesh:     return IM_COL32(235, 130, 52, 235);
    case AssetKind::Texture:  return IM_COL32(72, 152, 232, 235);
    case AssetKind::Material: return IM_COL32(196, 102, 235, 235);
    case AssetKind::Prefab:   return IM_COL32(48, 185, 135, 235);
    case AssetKind::Scene:    return IM_COL32(240, 186, 72, 235);
    case AssetKind::Script:   return IM_COL32(82, 204, 230, 235);
    case AssetKind::Audio:    return IM_COL32(242, 108, 152, 235);
    }
    return IM_COL32(180, 185, 195, 235);
}

const AssetEntry* FindMatchingEntry(const AssetManager* assets, const std::string& guidOrKey) {
    if (assets == nullptr || guidOrKey.empty()) {
        return nullptr;
    }
    const std::string resolvedKey = (guidOrKey == "builtin:cube") ? guidOrKey : assets->ResolveKey(guidOrKey);
    const std::vector<AssetEntry>& entries = assets->Entries();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].key == resolvedKey || (!entries[i].guid.empty() && entries[i].guid == guidOrKey)) {
            return &entries[i];
        }
    }
    return nullptr;
}

std::string PreferredReferenceToken(const AssetEntry& entry) {
    return entry.guid.empty() ? entry.key : entry.guid;
}

} // namespace

bool AssetMatchesFilter(const AssetEntry& entry,
                        AssetKind kind,
                        bool allowAnyKind,
                        const char* extensionFilter) {
    if (!allowAnyKind && entry.kind != kind) {
        return false;
    }
    return MatchesExtensionFilter(entry.key, extensionFilter);
}

bool DrawAssetField(const char* id,
                    AssetKind kind,
                    std::string& guidOrKey,
                    const AssetFieldContext& ctx,
                    const AssetFieldOptions& options) {
    using namespace ZealUI;
    const ThemePalette pal = BuildPalette();
    bool changed = false;

    ImGui::PushID(id);

    const AssetEntry* matched = FindMatchingEntry(ctx.assets, guidOrKey);
    std::string displayLabel = options.emptyLabel != nullptr ? std::string(options.emptyLabel) : std::string("(None)");
    if (matched != nullptr) {
        displayLabel = matched->label.empty() ? std::filesystem::path(matched->key).filename().string() : matched->label;
    } else if (!guidOrKey.empty()) {
        const std::string resolved = ctx.assets != nullptr ? ctx.assets->ResolveKey(guidOrKey) : guidOrKey;
        displayLabel = std::filesystem::path(resolved).filename().string();
        if (displayLabel.empty()) {
            displayLabel = resolved;
        }
    }

    const float rowH = std::max(ImGui::GetFrameHeight(), options.previewSize + 4.0f);
    const float pickBtnW = 26.0f;
    const float clearBtnW = (options.allowClear && !guidOrKey.empty()) ? 24.0f : 0.0f;
    const float spacing = 4.0f;
    const float extraW = pickBtnW + spacing + (clearBtnW > 0.0f ? (clearBtnW + spacing) : 0.0f);
    const float pillW = std::max(72.0f, ImGui::GetContentRegionAvail().x - extraW);

    const ImVec2 pillMin = ImGui::GetCursorScreenPos();
    const ImVec2 pillMax{pillMin.x + pillW, pillMin.y + rowH};

    // Detect active asset drag anywhere in the editor to show green/red compatibility border
    int dragCompat = 0; // 0 = no asset drag, 1 = compatible (green), -1 = incompatible (red)
    const ImGuiPayload* activeDrag = ImGui::GetDragDropPayload();
    if (activeDrag != nullptr && activeDrag->IsDataType(kAssetDragPayloadType) &&
        activeDrag->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
        const AssetDragPayload* dragData = static_cast<const AssetDragPayload*>(activeDrag->Data);
        const bool kindOk = options.allowAnyKind || (dragData->kind == kind);
        const bool extOk = MatchesExtensionFilter(dragData->key, options.extensionFilter);
        dragCompat = (kindOk && extOk) ? 1 : -1;
    }

    const bool clickedPill = ImGui::InvisibleButton("##AssetPill", {pillW, rowH});
    const bool pillHovered = ImGui::IsItemHovered();

    // Accept typed GUID drag-and-drop payload
    if (ImGui::BeginDragDropTarget()) {
        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetDragPayloadType);
        if (payload != nullptr && payload->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
            const AssetDragPayload* dropped = static_cast<const AssetDragPayload*>(payload->Data);
            const bool kindOk = options.allowAnyKind || (dropped->kind == kind);
            const bool extOk = MatchesExtensionFilter(dropped->key, options.extensionFilter);
            if (kindOk && extOk) {
                const std::string token = (dropped->guid[0] != '\0') ? std::string(dropped->guid) : std::string(dropped->key);
                if (token != guidOrKey) {
                    guidOrKey = token;
                    changed = true;
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    // Draw pill background, thumbnail/icon, label, and green/red drag border
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 bgCol = ImGui::GetColorU32(pillHovered ? pal.bgCardHeader : pal.bgInput);
    ImU32 borderCol = ImGui::GetColorU32(pillHovered ? pal.borderStrong : pal.borderSubtle);
    float borderWidth = 1.0f;
    if (dragCompat == 1) {
        borderCol = IM_COL32(68, 224, 128, 255);
        borderWidth = 2.0f;
    } else if (dragCompat == -1) {
        borderCol = IM_COL32(238, 82, 83, 255);
        borderWidth = 2.0f;
    }
    draw->AddRectFilled(pillMin, pillMax, bgCol, pal.rounding);
    draw->AddRect(pillMin, pillMax, borderCol, pal.rounding, 0, borderWidth);

    const float thumbSz = rowH - 6.0f;
    const ImVec2 thumbMin{pillMin.x + 3.0f, pillMin.y + 3.0f};
    const ImVec2 thumbMax{thumbMin.x + thumbSz, thumbMin.y + thumbSz};

    GLuint previewTex = 0;
    if (matched != nullptr) {
        if (ctx.getThumbnail) {
            previewTex = ctx.getThumbnail(*matched);
        } else if (matched->kind == AssetKind::Texture && ctx.assets != nullptr) {
            previewTex = ctx.assets->GetTexture(matched->key, false);
        }
    }

    if (previewTex != 0) {
        if (matched != nullptr && matched->kind == AssetKind::Texture) {
            RebelUI::DrawCheckerboard(*draw, thumbMin, thumbMax, 5.0f, 3.0f);
        }
        draw->AddImageRounded(static_cast<ImTextureID>(previewTex), thumbMin, thumbMax, {0.0f, 0.0f}, {1.0f, 1.0f},
                              IM_COL32_WHITE, 3.0f);
    } else {
        const AssetKind iconKind = (matched != nullptr) ? matched->kind : kind;
        draw->AddRectFilled(thumbMin, thumbMax, IM_COL32(24, 28, 36, 220), 3.0f);
        RebelUI::DrawIcon(*draw, IconForAssetKind(iconKind),
                          {thumbMin.x + thumbSz * 0.5f, thumbMin.y + thumbSz * 0.5f}, thumbSz * 0.65f,
                          guidOrKey.empty() ? ImGui::GetColorU32(pal.textMuted) : AccentForAssetKind(iconKind));
    }

    const ImVec2 textMin{thumbMax.x + 6.0f, pillMin.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f};
    const ImVec4 clipRect{textMin.x, pillMin.y, pillMax.x - 4.0f, pillMax.y};
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textMin,
                  ImGui::GetColorU32(guidOrKey.empty() ? pal.textMuted : pal.textPrimary), displayLabel.c_str(),
                  nullptr, 0.0f, &clipRect);

    if (pillHovered) {
        if (matched != nullptr) {
            ImGui::SetTooltip("%s\nGUID: %s\n%s", matched->key.c_str(),
                              matched->guid.empty() ? "(built-in)" : matched->guid.c_str(),
                              TR("Click to locate in Project. Drag an asset here to assign.",
                                 "Clic para localizar en Project. Arrastra un recurso aquí para asignar."));
        } else {
            ImGui::SetTooltip("%s", TR("Click to browse or drag an asset here.",
                                       "Clic para buscar o arrastra un recurso aquí."));
        }
    }

    static char sPickerSearch[ZealConstants::Buffers::AssetField::SPickerSearchCapacity]{};
    const char* popupId = "##AssetFieldPicker";

    if (clickedPill) {
        if (!guidOrKey.empty() && ctx.onPing) {
            ctx.onPing(guidOrKey);
        } else {
            sPickerSearch[0] = '\0';
            ImGui::OpenPopup(popupId);
        }
    }

    // Target-circle picker button opening the searchable asset selector
    ImGui::SameLine(0.0f, spacing);
    const ImVec2 btnMin = ImGui::GetCursorScreenPos();
    const bool openPicker = ImGui::InvisibleButton("##PickAssetBtn", {pickBtnW, rowH});
    const bool pickHovered = ImGui::IsItemHovered();
    draw->AddRectFilled(btnMin, {btnMin.x + pickBtnW, btnMin.y + rowH},
                        ImGui::GetColorU32(pickHovered ? pal.accentSoftHover : pal.bgCard), pal.rounding);
    draw->AddRect(btnMin, {btnMin.x + pickBtnW, btnMin.y + rowH},
                  ImGui::GetColorU32(pickHovered ? pal.accent : pal.borderSubtle), pal.rounding);
    const ImVec2 btnCenter{btnMin.x + pickBtnW * 0.5f, btnMin.y + rowH * 0.5f};
    const ImU32 targetCol = ImGui::GetColorU32(pickHovered ? pal.accentHover : pal.textSecondary);
    draw->AddCircle(btnCenter, 5.5f, targetCol, 16, 1.3f);
    draw->AddCircleFilled(btnCenter, 2.0f, targetCol, 12);
    if (pickHovered) {
        ImGui::SetTooltip("%s", TR("Browse assets...", "Buscar recursos..."));
    }
    if (openPicker) {
        sPickerSearch[0] = '\0';
        ImGui::OpenPopup(popupId);
    }

    // Optional Clear button when assigned
    if (clearBtnW > 0.0f) {
        ImGui::SameLine(0.0f, spacing);
        if (RebelUI::IconButton("##ClearAssetBtn", RebelUI::Icon::Close, TR("Clear asset", "Quitar recurso"),
                                {clearBtnW, rowH}, RebelUI::Kind::Destructive)) {
            guidOrKey.clear();
            changed = true;
        }
    }

    // Searchable Asset Picker Popup
    if (ImGui::BeginPopup(popupId)) {
        ImGui::SetNextItemWidth(240.0f);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputTextWithHint("##AssetSearch", TR("Search assets...", "Buscar recursos..."), sPickerSearch,
                                 sizeof(sPickerSearch));
        ImGui::Separator();

        if (ImGui::BeginChild("##AssetPickerList", {240.0f, 220.0f}, ImGuiChildFlags_None)) {
            if (options.allowClear) {
                const char* noneText = options.emptyLabel != nullptr ? options.emptyLabel : "(None)";
                if (ImGui::Selectable(noneText, guidOrKey.empty())) {
                    if (!guidOrKey.empty()) {
                        guidOrKey.clear();
                        changed = true;
                    }
                    ImGui::CloseCurrentPopup();
                }
            }

            if (ctx.assets != nullptr) {
                const std::string currentResolved =
                    (guidOrKey == "builtin:cube") ? guidOrKey : ctx.assets->ResolveKey(guidOrKey);
                const std::vector<AssetEntry>& entries = ctx.assets->Entries();
                for (std::size_t i = 0; i < entries.size(); ++i) {
                    const AssetEntry& entry = entries[i];
                    if (!AssetMatchesFilter(entry, kind, options.allowAnyKind, options.extensionFilter)) {
                        continue;
                    }
                    if (sPickerSearch[0] != '\0' && !ContainsCaseInsensitive(entry.label, sPickerSearch) &&
                        !ContainsCaseInsensitive(entry.key, sPickerSearch)) {
                        continue;
                    }
                    ImGui::PushID(static_cast<int>(i));
                    const bool isSelected =
                        (entry.key == currentResolved) || (!entry.guid.empty() && entry.guid == guidOrKey);
                    const std::string itemText =
                        entry.label.empty() ? std::filesystem::path(entry.key).filename().string() : entry.label;
                    if (ImGui::Selectable(itemText.c_str(), isSelected)) {
                        const std::string nextToken = PreferredReferenceToken(entry);
                        if (nextToken != guidOrKey) {
                            guidOrKey = nextToken;
                            changed = true;
                        }
                        ImGui::CloseCurrentPopup();
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", entry.key.c_str());
                    }
                    if (isSelected) {
                        ImGui::SetItemDefaultFocus();
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }

    ImGui::PopID();
    return changed;
}
