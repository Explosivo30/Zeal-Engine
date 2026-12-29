#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "../AssetOperations.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>

using namespace ZealEditorUtil;

void Editor::DrawProjectPanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    auto& prefs = Preferences();
    const std::string title = PanelTitle("Content Browser", "Navegador de Contenido", "Assets");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin(title.c_str(), pOpen);
    ImGui::PopStyleVar();

    const std::vector<AssetEntry>& entries = assets.Entries();
    int counts[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (const AssetEntry& e : entries) {
        ++counts[0];
        const int idx = static_cast<int>(e.kind) + 1;
        if (idx >= 1 && idx <= 7)
            ++counts[idx];
    }

    const float sidebarW = std::min(150.0f, std::max(116.0f, ImGui::GetContentRegionAvail().x * 0.22f));

    // Left Category Sidebar
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgToolbar);
    ImGui::BeginChild("##AssetSidebar", {sidebarW, 0.0f}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 wPos = ImGui::GetWindowPos();
        const ImVec2 wSz = ImGui::GetWindowSize();
        draw->AddLine({wPos.x + wSz.x - 1.0f, wPos.y}, {wPos.x + wSz.x - 1.0f, wPos.y + wSz.y},
                      ImGui::GetColorU32(pal.borderSubtle), 1.0f);

        struct CatDef {
            const char* en;
            const char* es;
            RebelUI::Icon icon;
        };
        const CatDef cats[8] = {
            {"All Assets", "Todos", RebelUI::Icon::AllAssets},
            {"Models", "Modelos", RebelUI::Icon::Cube},
            {"Textures", "Texturas", RebelUI::Icon::Texture},
            {"Materials", "Materiales", RebelUI::Icon::Mesh},
            {"Prefabs", "Prefabs", RebelUI::Icon::Prefab},
            {"Scenes", "Escenas", RebelUI::Icon::Scene},
            {"Scripts", "Scripts", RebelUI::Icon::Script},
            {"Audio", "Audio", RebelUI::Icon::Play}};

        ImGui::SetCursorPos({6.0f, 8.0f});
        for (int i = 0; i < 8; ++i) {
            ImGui::SetCursorPosX(6.0f);
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowW = sidebarW - 13.0f;
            const float rowH = 28.0f;
            const bool active = (assetTab == i);

            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##CatRow", {rowW, rowH})) {
                assetTab = i;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();

            if (active) {
                draw->AddRectFilled(rowMin, {rowMin.x + rowW, rowMin.y + rowH},
                                    ImGui::GetColorU32(hovered ? pal.accentSoftHover : pal.accentSoft), 4.0f);
                draw->AddRectFilled(rowMin, {rowMin.x + 3.0f, rowMin.y + rowH}, ImGui::GetColorU32(pal.accent), 2.0f);
            } else if (hovered) {
                draw->AddRectFilled(rowMin, {rowMin.x + rowW, rowMin.y + rowH}, ImGui::GetColorU32(pal.bgCardHeader),
                                    4.0f);
            }

            const float cy = rowMin.y + rowH * 0.5f;
            const ImU32 iconCol = ImGui::GetColorU32(active ? pal.accentHover : pal.textSecondary);
            RebelUI::DrawIcon(*draw, cats[i].icon, {rowMin.x + 15.0f, cy}, 13.0f, iconCol);

            const char* label = TR(cats[i].en, cats[i].es);
            const ImVec2 textSz = ImGui::CalcTextSize(label);
            draw->AddText({rowMin.x + 28.0f, cy - textSz.y * 0.5f},
                          ImGui::GetColorU32(active ? ImVec4{1, 1, 1, 1} : pal.textPrimary), label);

            char countBuf[ZealConstants::Buffers::ProjectPanel::CountBufCapacity];
            std::snprintf(countBuf, sizeof(countBuf), "%d", counts[i]);
            const ImVec2 cntSz = ImGui::CalcTextSize(countBuf);
            draw->AddText({rowMin.x + rowW - cntSz.x - 7.0f, cy - cntSz.y * 0.5f},
                          ImGui::GetColorU32(active ? pal.textSecondary : pal.textMuted), countBuf);

            if (i + 1 < 8)
                ImGui::Dummy({0.0f, 2.0f});
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 0.0f);

    // Right Content Area
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::BeginChild("##AssetMain", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    auto openCreateModal = [&](int kind, const char* defaultName) {
        projectCreateKind = kind;
        Zeal::Platform::CopyString(projectCreateBuf, defaultName);
        projectCreateModal = true;
    };

    auto drawCreateAssetMenu = [&]() {
        if (ImGui::MenuItem(TR("Folder", "Carpeta"))) openCreateModal(1, "NewFolder");
        if (ImGui::MenuItem(TR("Material (.zealmat)", "Material (.zealmat)"))) openCreateModal(2, "NewMaterial");
        if (ImGui::MenuItem(TR("C++ Script", "Script C++"))) openCreateModal(3, "NewScript");
        if (ImGui::MenuItem(TR("Scene (.zealscene)", "Escena (.zealscene)"))) openCreateModal(4, "NewScene");
    };

    // Keyboard shortcuts when Project panel is focused (F2 Rename, Del Delete, Ctrl+D Duplicate)
    if (!playing && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
        !selectedAssetKey.empty() && selectedAssetKey != "builtin:cube" && projectRenamingKey.empty()) {
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
            projectRenamingKey = selectedAssetKey;
            Zeal::Platform::CopyString(projectRenameBuf, std::filesystem::path(selectedAssetKey).stem().string());
            projectRenameFocus = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            projectDeleteKey = selectedAssetKey;
            projectDeleteModal = true;
        } else if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
            std::string newKey, err;
            if (AssetOperations::DuplicateAssetFile(assets.Root(), selectedAssetKey, newKey, err)) {
                assets.Scan();
                selectedAssetKey = newKey;
                Notify("Duplicated asset: " + std::filesystem::path(newKey).filename().string(), ToastKind::Success, 2.2f);
            } else if (!err.empty()) {
                Notify(err, ToastKind::Error, 3.0f);
            }
        }
    }

    // Top bar: Search (supports t:material, t:mesh...) + Create + Grid/List + Refresh + Thumbnail Size
    {
        const float createBtnW = 72.0f;
        const float viewBtnW = 46.0f;
        const float refreshW = 28.0f;
        const float sliderGroupW = prefs.assetListView ? 0.0f : 165.0f;
        const float avail = ImGui::GetContentRegionAvail().x;
        const bool showSlider = !prefs.assetListView && avail > 430.0f;
        const float fixedW = createBtnW + viewBtnW + refreshW + 18.0f + (showSlider ? sliderGroupW + 8.0f : 0.0f);
        const float searchW = std::max(80.0f, avail - fixedW);

        const ImVec2 searchPos = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemWidth(searchW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {24.0f, 5.0f});
        ImGui::InputTextWithHint("##Buscar", TR("Search assets (e.g. t:mat)...", "Buscar (ej. t:mat)..."), filter,
                                 sizeof(filter));
        ImGui::PopStyleVar();
        RebelUI::DrawIcon(*ImGui::GetWindowDrawList(), RebelUI::Icon::Search,
                          {searchPos.x + 12.0f, searchPos.y + ImGui::GetFrameHeight() * 0.5f}, 12.0f,
                          ImGui::GetColorU32(pal.textMuted));

        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Create", "Crear"), {createBtnW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary,
                            false, RebelUI::Icon::Plus)) {
            ImGui::OpenPopup("##CreateAssetTopMenu");
        }
        if (ImGui::BeginPopup("##CreateAssetTopMenu")) {
            drawCreateAssetMenu();
            ImGui::EndPopup();
        }

        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::Button(prefs.assetListView ? TR("Grid", "Red") : TR("List", "Lista"),
                            {viewBtnW, ImGui::GetFrameHeight()}, RebelUI::Kind::Utility)) {
            prefs.assetListView = !prefs.assetListView;
            prefs.Save();
        }

        ImGui::SameLine(0.0f, 4.0f);
        if (RebelUI::IconButton("##RefreshAssets", RebelUI::Icon::Refresh,
                                TR("Refresh assets & rebuild thumbnails", "Actualizar recursos y miniaturas"),
                                {refreshW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            assets.Scan();
            ClearThumbnails();
        }

        if (showSlider) {
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(pal.textMuted, "%s", TR("Size:", "Tam:"));
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::SetNextItemWidth(104.0f);
            if (ImGui::SliderFloat("##ThumbSize", &prefs.thumbnailSize, ZealConstants::Editor::ProjectPanel::MinThumbSize, ZealConstants::Editor::ProjectPanel::MaxThumbSize, "%.0f px")) {
                prefs.Save();
            }
        }
    }

    ImGui::BeginDisabled(playing && assetTab != 6);
    if (assetTab == 5) {
        ImGui::Spacing();
        ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x - 104.0f));
        ImGui::InputText("##EscenaNombre", sceneName, sizeof(sceneName));
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Save", "Guardar"), {96.0f, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Save)) {
            SaveScene();
        }
    }
    ImGui::Spacing();

    const std::string queryStr(filter);
    int thumbBudget = 2;
    bool needRescan = false;

    auto activateAssetEntry = [&](const AssetEntry& e) {
        const uint32_t activeId = selection.Active();
        if (e.kind == AssetKind::Clip || e.kind == AssetKind::AnimatorGraph ||
            e.kind == AssetKind::Expressions || e.kind == AssetKind::ControlRig)
            OpenAnimation(activeId, e.key);
        else if (e.kind == AssetKind::Script)
            OpenScript(e.key);
        else if (e.kind == AssetKind::Scene)
            OpenScene(assets.Path(e.key));
        else if (e.kind == AssetKind::Mesh)
            AddMesh(e.key, {0, 0, 0});
        else if (e.kind == AssetKind::Prefab)
            AddPrefab(e.key, {0, 0, 0});
        else if (e.kind == AssetKind::Material && activeId != 0)
            AssignMaterialToObject(activeId, 0, e.guid.empty() ? e.key : e.guid);
        else if (e.kind == AssetKind::Texture && activeId != 0)
            AssignTextureToObject(activeId, e.guid.empty() ? e.key : e.guid);
        else if (e.kind == AssetKind::Audio)
            audioEngine.PlayOneShot(e.guid.empty() ? e.key : e.guid, assets, 1.0f, 1.0f, AudioBus::SFX);
    };

    auto drawAssetContextMenu = [&](const AssetEntry& e) {
        if (!ImGui::BeginPopupContextItem("##AssetCtx")) return;
        selectedAssetKey = e.key;
        const char* actionText = e.kind == AssetKind::Mesh     ? TR("Add to Scene", "Añadir a la escena")
                                 : e.kind == AssetKind::Prefab ? TR("Instantiate Prefab", "Instanciar prefab")
                                 : (e.kind == AssetKind::Texture || e.kind == AssetKind::Material)
                                     ? TR("Apply to Selected Object", "Aplicar al objeto seleccionado")
                                 : e.kind == AssetKind::Scene ? TR("Open Scene", "Abrir escena")
                                 : e.kind == AssetKind::Audio ? TR("Preview Audio", "Escuchar audio")
                                                              : e.kind == AssetKind::Script ? TR("Open Script", "Abrir script")
                                 : TR("Open Animation Studio", "Abrir estudio de animación");
        if (ImGui::MenuItem(actionText)) activateAssetEntry(e);
        if (e.key != "builtin:cube") {
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Rename", "Renombrar"), "F2")) {
                projectRenamingKey = e.key;
                Zeal::Platform::CopyString(projectRenameBuf, std::filesystem::path(e.key).stem().string());
                projectRenameFocus = true;
            }
            if (ImGui::MenuItem(TR("Duplicate", "Duplicar"), "Ctrl+D")) {
                std::string newKey, err;
                if (AssetOperations::DuplicateAssetFile(assets.Root(), e.key, newKey, err)) {
                    needRescan = true;
                    selectedAssetKey = newKey;
                    Notify("Duplicated: " + std::filesystem::path(newKey).filename().string(), ToastKind::Success, 2.2f);
                } else if (!err.empty()) {
                    Notify(err, ToastKind::Error, 3.0f);
                }
            }
            if (ImGui::MenuItem(TR("Delete", "Eliminar"), "Del")) {
                projectDeleteKey = e.key;
                projectDeleteModal = true;
            }
            if (ImGui::MenuItem(TR("Show in File Manager", "Mostrar en el explorador"))) {
                Zeal::Platform::RevealInFileManager(assets.Path(e.key));
            }
        }
        ImGui::Separator();
        if (ImGui::BeginMenu(TR("Create", "Crear"))) {
            drawCreateAssetMenu();
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(TR("Refresh Assets", "Actualizar recursos"))) {
            needRescan = true;
        }
        ImGui::EndPopup();
    };

    auto beginAssetDragSource = [&](const AssetEntry& e, const ThumbnailEntry* thumb) {
        if (!ImGui::BeginDragDropSource()) return;
        AssetDragPayload dragPayload{};
        dragPayload.kind = e.kind;
        Zeal::Platform::CopyString(dragPayload.guid, e.guid);
        Zeal::Platform::CopyString(dragPayload.key, e.key);
        ImGui::SetDragDropPayload(kAssetDragPayloadType, &dragPayload, sizeof(AssetDragPayload));
        if (thumb && thumb->texture) {
            const ImVec2 uv0 = thumb->flipY ? ImVec2{0, 1} : ImVec2{0, 0};
            const ImVec2 uv1 = thumb->flipY ? ImVec2{1, 0} : ImVec2{1, 1};
            ImGui::Image(static_cast<ImTextureID>(thumb->texture), {36.0f, 36.0f}, uv0, uv1);
            ImGui::SameLine(0.0f, 8.0f);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(e.label.c_str());
        ImGui::EndDragDropSource();
    };

    // Asset Content Container (also accepts Hierarchy "ENGINE_OBJECT" drop to create a Prefab!)
    const ImVec2 contentAvail = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("##AssetContentDropArea", contentAvail, ImGuiChildFlags_None);
    const ImVec2 dropMin = ImGui::GetWindowPos();
    const ImVec2 dropMax{dropMin.x + ImGui::GetWindowWidth(), dropMin.y + ImGui::GetWindowHeight()};
    const ImGuiPayload* curPayload = ImGui::GetDragDropPayload();
    const bool draggingSceneObj = curPayload != nullptr && curPayload->IsDataType("ENGINE_OBJECT");

    if (prefs.assetListView) {
        // Compact List View
        if (ImGui::BeginTable("AssetListTable", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
            for (const AssetEntry& e : entries) {
                if (assetTab != 0 && (static_cast<int>(e.kind) + 1) != assetTab) continue;
                if (!AssetOperations::MatchesAssetQuery(e, queryStr)) continue;

                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(e.key.c_str());
                const bool isSelected = (selectedAssetKey == e.key);
                if (pingScrollRequested && pingAssetKey == e.key) {
                    ImGui::SetScrollHereY(0.5f);
                    pingScrollRequested = false;
                }
                if (projectRenamingKey == e.key) {
                    if (projectRenameFocus) {
                        ImGui::SetKeyboardFocusHere();
                        projectRenameFocus = false;
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    const bool enter = ImGui::InputText("##AssetRename", projectRenameBuf, sizeof(projectRenameBuf),
                                                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                    const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape);
                    if (esc) {
                        projectRenamingKey.clear();
                    } else if (enter || (!ImGui::IsItemActive() && ImGui::IsItemDeactivated())) {
                        std::string newKey, err;
                        if (AssetOperations::RenameAssetPreservingGuid(assets.Root(), e.key, projectRenameBuf, newKey, err)) {
                            needRescan = true;
                            selectedAssetKey = newKey;
                            Notify("Renamed (GUID preserved)", ToastKind::Success, 2.2f);
                        } else if (!err.empty()) {
                            Notify(err, ToastKind::Error, 3.0f);
                        }
                        projectRenamingKey.clear();
                    }
                } else {
                    if (ImGui::Selectable(e.label.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns)) {
                        selectedAssetKey = e.key;
                        SelectAssetForInspector(e.key);
                    }
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                        activateAssetEntry(e);
                    }
                    drawAssetContextMenu(e);
                    beginAssetDragSource(e, nullptr);
                }
                ImGui::TableNextColumn();
                ImGui::TextColored(pal.textMuted, "%s", e.key.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    } else {
        // Responsive Thumbnail Card Grid
        const float thumbBox = prefs.thumbnailSize;
        const float cardWidth = thumbBox + 14.0f;
        const float labelHeight = 26.0f;
        const float cardHeight = thumbBox + labelHeight + 10.0f;
        const float cellGap = 10.0f;
        const int cols = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + cellGap) / (cardWidth + cellGap)));

        if (ImGui::BeginTable("AssetCardGrid", cols, ImGuiTableFlags_ScrollY, ImGui::GetContentRegionAvail())) {
            for (const auto& e : entries) {
                if (assetTab != 0 && (static_cast<int>(e.kind) + 1) != assetTab)
                    continue;
                if (!AssetOperations::MatchesAssetQuery(e, queryStr))
                    continue;

                ImGui::TableNextColumn();
                ImGui::PushID(e.key.c_str());

                const ImVec2 p = ImGui::GetCursorScreenPos();
                const ImVec2 pMax{p.x + cardWidth, p.y + cardHeight};
                const bool isSelected = (selectedAssetKey == e.key);
                const bool isPinged = (pingHighlightTimer > 0.0f && pingAssetKey == e.key);
                if (pingScrollRequested && pingAssetKey == e.key) {
                    ImGui::SetScrollHereY(0.5f);
                    pingScrollRequested = false;
                }
                ImDrawList* draw = ImGui::GetWindowDrawList();

                ImGui::InvisibleButton("##CardItem", {cardWidth, cardHeight});
                const bool hovered = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked(0)) {
                    selectedAssetKey = e.key;
                    SelectAssetForInspector(e.key);
                }

                const ImU32 cardBg = ImGui::GetColorU32(isSelected ? pal.accentSoft
                                                        : hovered  ? pal.bgCardHeader
                                                                   : pal.bgCard);
                const ImU32 cardBorder = isPinged ? IM_COL32(90, 235, 145, 255)
                                                  : ImGui::GetColorU32(isSelected ? pal.accent
                                                                       : hovered  ? pal.borderStrong
                                                                                  : pal.borderSubtle);
                const float borderThickness = isPinged ? 2.4f : (isSelected ? 1.6f : 1.0f);
                draw->AddRectFilled(p, pMax, cardBg, pal.rounding + 1.0f);
                draw->AddRect(p, pMax, cardBorder, pal.rounding + 1.0f, 0, borderThickness);

                const ImVec2 prevMin{p.x + 7.0f, p.y + 7.0f};
                const ImVec2 prevMax{p.x + cardWidth - 7.0f, p.y + 7.0f + thumbBox};
                const float prevW = prevMax.x - prevMin.x;
                const float prevH = prevMax.y - prevMin.y;

                ImU32 typeStrip = IM_COL32(235, 130, 52, 230);
                RebelUI::Icon fallbackIcon = RebelUI::Icon::Cube;
                if (e.kind == AssetKind::Texture) {
                    typeStrip = IM_COL32(72, 152, 232, 230);
                    fallbackIcon = RebelUI::Icon::Texture;
                } else if (e.kind == AssetKind::Material) {
                    typeStrip = IM_COL32(196, 102, 235, 230);
                    fallbackIcon = RebelUI::Icon::Mesh;
                } else if (e.kind == AssetKind::Prefab) {
                    typeStrip = IM_COL32(48, 185, 135, 230);
                    fallbackIcon = RebelUI::Icon::Prefab;
                } else if (e.kind == AssetKind::Scene) {
                    typeStrip = ImGui::GetColorU32(pal.accent);
                    fallbackIcon = RebelUI::Icon::Scene;
                } else if (e.kind == AssetKind::Script) {
                    typeStrip = IM_COL32(82, 204, 230, 230);
                    fallbackIcon = RebelUI::Icon::Script;
                } else if (e.kind == AssetKind::Audio) {
                    typeStrip = IM_COL32(242, 108, 152, 230);
                    fallbackIcon = RebelUI::Icon::Play;
                }

                if (e.kind == AssetKind::Texture) {
                    RebelUI::DrawCheckerboard(*draw, prevMin, prevMax, 8.0f, pal.rounding - 1.0f);
                } else {
                    const ImU32 gradTop = IM_COL32(28, 32, 40, 255);
                    const ImU32 gradBot = IM_COL32(14, 16, 21, 255);
                    draw->AddRectFilledMultiColor(prevMin, prevMax, gradTop, gradTop, gradBot, gradBot);
                }

                const ThumbnailEntry* thumb = GetThumbnail(e, thumbBudget);
                if (thumb && thumb->texture) {
                    const float pad = (e.kind == AssetKind::Texture || e.kind == AssetKind::Scene) ? 2.0f : 4.0f;
                    const float maxW = prevW - pad * 2.0f;
                    const float maxH = prevH - pad * 2.0f;
                    float drawW = maxW;
                    float drawH = maxH;
                    if (thumb->aspect > 1.0f) {
                        drawH = maxW / thumb->aspect;
                        if (drawH > maxH) { drawH = maxH; drawW = maxH * thumb->aspect; }
                    } else if (thumb->aspect > 0.0f) {
                        drawW = maxH * thumb->aspect;
                        if (drawW > maxW) { drawW = maxW; drawH = maxW / thumb->aspect; }
                    }
                    const ImVec2 imgMin{prevMin.x + (prevW - drawW) * 0.5f, prevMin.y + (prevH - drawH) * 0.5f};
                    const ImVec2 imgMax{imgMin.x + drawW, imgMin.y + drawH};
                    const ImVec2 uv0 = thumb->flipY ? ImVec2{0.0f, 1.0f} : ImVec2{0.0f, 0.0f};
                    const ImVec2 uv1 = thumb->flipY ? ImVec2{1.0f, 0.0f} : ImVec2{1.0f, 1.0f};
                    draw->AddImageRounded(static_cast<ImTextureID>(thumb->texture), imgMin, imgMax, uv0, uv1,
                                          IM_COL32_WHITE, 3.0f);
                } else if (e.kind == AssetKind::Material) {
                    // Render shaded material swatch preview using the material's albedo & emissive colors
                    const MaterialAsset* mat = assets.GetMaterial(e.key);
                    const glm::vec4 c = mat ? mat->albedoColor : glm::vec4(0.75f, 0.75f, 0.8f, 1.0f);
                    const ImVec2 center{(prevMin.x + prevMax.x) * 0.5f, (prevMin.y + prevMax.y) * 0.5f};
                    const float rad = std::min(prevW, prevH) * 0.34f;
                    const ImU32 baseCol = IM_COL32(static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 230.0f),
                                                   static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 230.0f),
                                                   static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 230.0f), 255);
                    const ImU32 hiCol = IM_COL32(static_cast<int>(std::min(1.0f, c.r + 0.35f) * 255.0f),
                                                 static_cast<int>(std::min(1.0f, c.g + 0.35f) * 255.0f),
                                                 static_cast<int>(std::min(1.0f, c.b + 0.35f) * 255.0f), 190);
                    draw->AddCircleFilled(center, rad, baseCol, 28);
                    draw->AddCircleFilled({center.x - rad * 0.28f, center.y - rad * 0.28f}, rad * 0.36f, hiCol, 20);
                    draw->AddCircle(center, rad, IM_COL32(255, 255, 255, 70), 28, 1.2f);
                } else {
                    const float cx = (prevMin.x + prevMax.x) * 0.5f;
                    const float cy = (prevMin.y + prevMax.y) * 0.5f;
                    RebelUI::DrawIcon(*draw, fallbackIcon, {cx, cy - (e.kind == AssetKind::Script ? 7.0f : 0.0f)},
                                      std::min(34.0f, thumbBox * 0.36f), typeStrip);
                    if (e.kind == AssetKind::Script) {
                        const ImVec2 tagSz = ImGui::CalcTextSize("C++");
                        draw->AddText({cx - tagSz.x * 0.5f, cy + 12.0f}, ImGui::GetColorU32(pal.textSecondary), "C++");
                    }
                }

                draw->AddRectFilled({prevMin.x, prevMax.y - 2.5f}, prevMax, typeStrip, 1.0f);
                draw->AddRect(prevMin, prevMax, ImGui::GetColorU32(pal.borderSubtle), pal.rounding - 1.0f);

                const ImVec2 labelMin{p.x + 6.0f, prevMax.y + 5.0f};
                const ImVec2 labelMax{p.x + cardWidth - 6.0f, pMax.y - 4.0f};
                if (projectRenamingKey == e.key) {
                    ImGui::SetCursorScreenPos({labelMin.x, labelMin.y - 2.0f});
                    ImGui::SetNextItemWidth(labelMax.x - labelMin.x);
                    if (projectRenameFocus) {
                        ImGui::SetKeyboardFocusHere();
                        projectRenameFocus = false;
                    }
                    const bool enter = ImGui::InputText("##AssetRename", projectRenameBuf, sizeof(projectRenameBuf),
                                                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                    const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape);
                    if (esc) {
                        projectRenamingKey.clear();
                    } else if (enter || (!ImGui::IsItemActive() && ImGui::IsItemDeactivated())) {
                        std::string newKey, err;
                        if (AssetOperations::RenameAssetPreservingGuid(assets.Root(), e.key, projectRenameBuf, newKey, err)) {
                            needRescan = true;
                            selectedAssetKey = newKey;
                            Notify("Renamed (GUID preserved)", ToastKind::Success, 2.2f);
                        } else if (!err.empty()) {
                            Notify(err, ToastKind::Error, 3.0f);
                        }
                        projectRenamingKey.clear();
                    }
                } else {
                    const float labelWrapW = labelMax.x - labelMin.x;
                    const ImVec4 labelClip{labelMin.x, labelMin.y, labelMax.x, labelMax.y};
                    const ImVec2 singleSz = ImGui::CalcTextSize(e.label.c_str());
                    const float textX = singleSz.x < labelWrapW ? (labelMin.x + (labelWrapW - singleSz.x) * 0.5f) : labelMin.x;
                    const float textY =
                        singleSz.x < labelWrapW
                            ? (labelMin.y + std::max(0.0f, (labelMax.y - labelMin.y - singleSz.y * 0.92f) * 0.45f))
                            : labelMin.y;
                    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.92f, {textX, textY},
                                  ImGui::GetColorU32(isSelected ? ImVec4{1, 1, 1, 1} : pal.textPrimary), e.label.c_str(),
                                  nullptr, labelWrapW, &labelClip);
                }

                if (hovered) {
                    ImGui::SetTooltip("%s\n%s", e.key.c_str(),
                                      TR("Double-click to open/add. F2 rename. Drag into Scene/Hierarchy/Inspector.",
                                         "Doble clic para abrir/añadir. F2 renombrar. Arrastra a Escena/Jerarquía/Inspector."));
                }
                if (hovered && ImGui::IsMouseDoubleClicked(0)) {
                    activateAssetEntry(e);
                }
                drawAssetContextMenu(e);
                beginAssetDragSource(e, thumb);

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // Right-click on empty Content Browser area -> Create menu
    if (ImGui::BeginPopupContextWindow("##ProjectBgCtx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        if (ImGui::BeginMenu(TR("Create", "Crear"))) {
            drawCreateAssetMenu();
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Refresh Assets", "Actualizar recursos"))) {
            needRescan = true;
        }
        ImGui::EndPopup();
    }

    // Visual green border when dragging a Hierarchy GameObject over Content Browser to save as Prefab
    if (draggingSceneObj) {
        ImGui::GetWindowDrawList()->AddRect(dropMin, dropMax, IM_COL32(68, 224, 128, 220), 4.0f, 0, 2.5f);
    }
    ImGui::EndChild();

    // Accept Hierarchy GameObject dropped onto Content Browser -> create Prefab!
    if (!playing && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ENGINE_OBJECT")) {
            if (payload->DataSize == static_cast<int>(sizeof(uint32_t))) {
                const uint32_t droppedObjId = *static_cast<const uint32_t*>(payload->Data);
                SaveObjectAsPrefab(droppedObjId);
            }
        }
        ImGui::EndDragDropTarget();
    }

    // Create Asset Modal
    if (projectCreateModal) {
        ImGui::OpenPopup("##CreateAssetModal");
        projectCreateModal = false;
    }
    if (ImGui::BeginPopupModal("##CreateAssetModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const char* heading = projectCreateKind == 1   ? TR("New Folder", "Nueva carpeta")
                              : projectCreateKind == 2 ? TR("New Material (.zealmat)", "Nuevo material (.zealmat)")
                              : projectCreateKind == 3 ? TR("New C++ Script", "Nuevo script C++")
                                                       : TR("New Starter Scene", "Nueva escena plantilla");
        ImGui::TextUnformatted(heading);
        ImGui::Spacing();
        ImGui::SetNextItemWidth(240.0f);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool submitted = ImGui::InputText("##CreateAssetName", projectCreateBuf, sizeof(projectCreateBuf),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (submitted || RebelUI::Button(TR("Create", "Crear"), {100.0f, 26.0f}, RebelUI::Kind::Primary)) {
            std::string newKey, err;
            bool ok = false;
            if (projectCreateKind == 1) {
                ok = AssetOperations::CreateAssetFolder(assets.Root(), projectCreateBuf, err);
            } else if (projectCreateKind == 2) {
                ok = AssetOperations::CreateMaterialFile(assets.Root(), projectCreateBuf, newKey, err);
            } else if (projectCreateKind == 3) {
                try {
                    CreateScriptSource(assets.Root(), projectCreateBuf);
                    newKey = std::string("Scripts/Script_") + projectCreateBuf + ".cpp";
                    ok = true;
                } catch (const std::exception& ex) {
                    err = ex.what();
                }
            } else if (projectCreateKind == 4) {
                ok = AssetOperations::CreateTemplateSceneFile(assets.Root(), projectCreateBuf, newKey, err);
            }
            if (ok) {
                needRescan = true;
                if (!newKey.empty()) {
                    selectedAssetKey = newKey;
                    SelectAssetForInspector(newKey);
                }
                Notify(std::string(heading) + " created", ToastKind::Success, 2.5f);
                ImGui::CloseCurrentPopup();
            } else if (!err.empty()) {
                Notify(err, ToastKind::Error, 3.5f);
            }
        }
        ImGui::SameLine();
        if (RebelUI::Button(TR("Cancel", "Cancelar"), {100.0f, 26.0f}, RebelUI::Kind::Secondary)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Delete Asset Confirmation Modal
    if (projectDeleteModal) {
        ImGui::OpenPopup("##DeleteAssetModal");
        projectDeleteModal = false;
    }
    if (ImGui::BeginPopupModal("##DeleteAssetModal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s\n%s", TR("Delete this asset permanently from disk?", "¿Eliminar este recurso permanentemente?"),
                    projectDeleteKey.c_str());
        ImGui::Spacing();
        if (RebelUI::Button(TR("Delete", "Eliminar"), {100.0f, 26.0f}, RebelUI::Kind::Destructive)) {
            std::string err;
            if (AssetOperations::DeleteAssetFile(assets.Root(), projectDeleteKey, err)) {
                needRescan = true;
                if (selectedAssetKey == projectDeleteKey) selectedAssetKey.clear();
                if (inspectedAssetKey == projectDeleteKey) inspectedAssetKey.clear();
                Notify("Deleted " + std::filesystem::path(projectDeleteKey).filename().string(), ToastKind::Info, 2.5f);
            } else if (!err.empty()) {
                Notify(err, ToastKind::Error, 3.5f);
            }
            projectDeleteKey.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (RebelUI::Button(TR("Cancel", "Cancelar"), {100.0f, 26.0f}, RebelUI::Kind::Secondary)) {
            projectDeleteKey.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (needRescan) {
        assets.Scan();
        ClearThumbnails();
    }

    ImGui::EndDisabled();
    ImGui::EndChild();
    ImGui::End();
}

namespace {
class ProjectPanel final : public EditorPanel {
public:
    const char* Id() const override { return "Project"; }
    const char* Name() const override { return ZealUI::TR("Content Browser", "Navegador de Contenido"); }
    void Draw(Editor& editor, float) override { editor.DrawProjectPanel(&open); }
};
} // namespace

std::unique_ptr<EditorPanel> CreateProjectPanel() {
    return std::make_unique<ProjectPanel>();
}
