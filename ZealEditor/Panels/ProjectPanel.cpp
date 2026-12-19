#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../ScriptInspector.h"
#include "../ViewportInput.h"
#include "../../EngineRuntimeZeal/Debug.h"
#include "../../EngineRuntimeZeal/EngineAPI.h"
#include "../../EngineRuntimeZeal/Platform.h"
#include "../../EngineRuntimeZeal/SceneManager.h"
#include "../../EngineRuntimeZeal/ZealTime.h"

#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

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
    int counts[7] = {0, 0, 0, 0, 0, 0, 0};
    for (const AssetEntry& e : entries) {
        ++counts[0];
        const int idx = static_cast<int>(e.kind) + 1;
        if (idx >= 1 && idx <= 6)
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
        const CatDef cats[7] = {
            {"All Assets", "Todos", RebelUI::Icon::AllAssets},
            {"Models", "Modelos", RebelUI::Icon::Cube},
            {"Textures", "Texturas", RebelUI::Icon::Texture},
            {"Materials", "Materiales", RebelUI::Icon::Mesh},
            {"Prefabs", "Prefabs", RebelUI::Icon::Prefab},
            {"Scenes", "Escenas", RebelUI::Icon::Scene},
            {"Scripts", "Scripts", RebelUI::Icon::Script}};

        ImGui::SetCursorPos({6.0f, 8.0f});
        for (int i = 0; i < 7; ++i) {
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

            char countBuf[16];
            std::snprintf(countBuf, sizeof(countBuf), "%d", counts[i]);
            const ImVec2 cntSz = ImGui::CalcTextSize(countBuf);
            draw->AddText({rowMin.x + rowW - cntSz.x - 7.0f, cy - cntSz.y * 0.5f},
                          ImGui::GetColorU32(active ? pal.textSecondary : pal.textMuted), countBuf);

            if (i + 1 < 7)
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

    // Top bar: Search + Refresh + Thumbnail Size Slider
    {
        const float sliderGroupW = 195.0f;
        const float refreshW = 28.0f;
        const float avail = ImGui::GetContentRegionAvail().x;
        const bool showSlider = avail > 340.0f;
        const float searchW = std::max(80.0f, avail - refreshW - 8.0f - (showSlider ? sliderGroupW + 8.0f : 0.0f));

        const ImVec2 searchPos = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemWidth(searchW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {24.0f, 5.0f});
        ImGui::InputTextWithHint("##Buscar", TR("Search assets...", "Buscar recursos..."), filter, sizeof(filter));
        ImGui::PopStyleVar();
        RebelUI::DrawIcon(*ImGui::GetWindowDrawList(), RebelUI::Icon::Search,
                          {searchPos.x + 12.0f, searchPos.y + ImGui::GetFrameHeight() * 0.5f}, 12.0f,
                          ImGui::GetColorU32(pal.textMuted));

        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::IconButton("##RefreshAssets", RebelUI::Icon::Refresh,
                                TR("Refresh assets & rebuild thumbnails", "Actualizar recursos y miniaturas"),
                                {refreshW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary)) {
            assets.Scan();
            ClearThumbnails();
        }

        if (showSlider) {
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(pal.textMuted, "%s", TR("Size:", "Tamaño:"));
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::SetNextItemWidth(118.0f);
            if (ImGui::SliderFloat("##ThumbSize", &prefs.thumbnailSize, 68.0f, 156.0f, "%.0f px")) {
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

    // Responsive Thumbnail Card Grid
    const float thumbBox = prefs.thumbnailSize;
    const float cardWidth = thumbBox + 14.0f;
    const float labelHeight = 26.0f;
    const float cardHeight = thumbBox + labelHeight + 10.0f;
    const float cellGap = 10.0f;
    const float availWidth = ImGui::GetContentRegionAvail().x;
    const int cols = std::max(1, static_cast<int>((availWidth + cellGap) / (cardWidth + cellGap)));

    int thumbBudget = 2; // Progressive generation: max 2 new thumbnails per frame so UI stays silky smooth.

    if (ImGui::BeginTable("AssetCardGrid", cols, ImGuiTableFlags_ScrollY, ImGui::GetContentRegionAvail())) {
        for (const auto& e : entries) {
            if (assetTab != 0 && (static_cast<int>(e.kind) + 1) != assetTab)
                continue;
            if (filter[0] != 0 && !Contains(e.label, filter) && !Contains(e.key, filter))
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

            // Hitbox button
            ImGui::InvisibleButton("##CardItem", {cardWidth, cardHeight});
            const bool hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(0)) {
                selectedAssetKey = e.key;
            }

            // Card container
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

            // Thumbnail studio frame
            const ImVec2 prevMin{p.x + 7.0f, p.y + 7.0f};
            const ImVec2 prevMax{p.x + cardWidth - 7.0f, p.y + 7.0f + thumbBox};
            const float prevW = prevMax.x - prevMin.x;
            const float prevH = prevMax.y - prevMin.y;

            // Type accent strip color
            ImU32 typeStrip = IM_COL32(235, 130, 52, 230); // Mesh orange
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
            }

            // Studio gradient backdrop (or checkerboard for textures)
            if (e.kind == AssetKind::Texture) {
                RebelUI::DrawCheckerboard(*draw, prevMin, prevMax, 8.0f, pal.rounding - 1.0f);
            } else {
                const ImU32 gradTop = IM_COL32(28, 32, 40, 255);
                const ImU32 gradBot = IM_COL32(14, 16, 21, 255);
                draw->AddRectFilledMultiColor(prevMin, prevMax, gradTop, gradTop, gradBot, gradBot);
            }

            // Render actual cached thumbnail if available (2D texture, 3D mesh/prefab, or captured scene)
            const ThumbnailEntry* thumb = GetThumbnail(e, thumbBudget);
            if (thumb && thumb->texture) {
                const float pad = (e.kind == AssetKind::Texture || e.kind == AssetKind::Scene) ? 2.0f : 4.0f;
                const float maxW = prevW - pad * 2.0f;
                const float maxH = prevH - pad * 2.0f;
                float drawW = maxW;
                float drawH = maxH;
                if (thumb->aspect > 1.0f) {
                    drawH = maxW / thumb->aspect;
                    if (drawH > maxH) {
                        drawH = maxH;
                        drawW = maxH * thumb->aspect;
                    }
                } else if (thumb->aspect > 0.0f) {
                    drawW = maxH * thumb->aspect;
                    if (drawW > maxW) {
                        drawW = maxW;
                        drawH = maxW / thumb->aspect;
                    }
                }
                const ImVec2 imgMin{prevMin.x + (prevW - drawW) * 0.5f, prevMin.y + (prevH - drawH) * 0.5f};
                const ImVec2 imgMax{imgMin.x + drawW, imgMin.y + drawH};
                const ImVec2 uv0 = thumb->flipY ? ImVec2{0.0f, 1.0f} : ImVec2{0.0f, 0.0f};
                const ImVec2 uv1 = thumb->flipY ? ImVec2{1.0f, 0.0f} : ImVec2{1.0f, 1.0f};
                draw->AddImageRounded(static_cast<ImTextureID>(thumb->texture), imgMin, imgMax, uv0, uv1,
                                      IM_COL32_WHITE, 3.0f);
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

            // Crisp type accent strip along bottom of thumbnail preview
            draw->AddRectFilled({prevMin.x, prevMax.y - 2.5f}, prevMax, typeStrip, 1.0f);
            draw->AddRect(prevMin, prevMax, ImGui::GetColorU32(pal.borderSubtle), pal.rounding - 1.0f);

            // Clean wrapped label (up to 2 lines, never truncated at 9 chars)
            const ImVec2 labelMin{p.x + 6.0f, prevMax.y + 5.0f};
            const ImVec2 labelMax{p.x + cardWidth - 6.0f, pMax.y - 4.0f};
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

            if (hovered) {
                ImGui::SetTooltip("%s\n%s", e.key.c_str(),
                                  TR("Double-click to open/add. Drag into Scene or Inspector.",
                                     "Doble clic para abrir/añadir. Arrastra a la Escena o Inspector."));
            }

            auto activateAsset = [&]() {
                if (e.kind == AssetKind::Script)
                    OpenScript(e.key);
                else if (e.kind == AssetKind::Scene)
                    OpenScene(assets.Path(e.key));
                else if (e.kind == AssetKind::Mesh) {
                    Remember();
                    AddMesh(e.key, {0, 0, 0});
                } else if (e.kind == AssetKind::Prefab)
                    AddPrefab(e.key, {0, 0, 0});
                else if (e.kind == AssetKind::Material && scene.Find(selected)) {
                    if (IsObjectLockedByOther(selected)) {
                        const std::optional<CollabPeerInfo> owner = CollabLockOwnerInfo(selected);
                        Log("Collab: cannot assign material — locked by " +
                            (owner ? owner->name : std::string("another user")) + ".");
                    } else {
                        Remember("Assign Material");
                        GameObject* targetObj = scene.Find(selected);
                        if (targetObj->materials.empty()) {
                            targetObj->materials.resize(1);
                        }
                        targetObj->materials[0] = e.guid.empty() ? e.key : e.guid;
                        SendObjectToCollab(selected);
                    }
                } else if (e.kind == AssetKind::Texture && scene.Find(selected)) {
                    if (IsObjectLockedByOther(selected)) {
                        const std::optional<CollabPeerInfo> owner = CollabLockOwnerInfo(selected);
                        Log("Collab: cannot assign texture — locked by " +
                            (owner ? owner->name : std::string("another user")) + ".");
                    } else {
                        Remember("Assign Texture");
                        scene.Find(selected)->texture = e.guid.empty() ? e.key : e.guid;
                        SendObjectToCollab(selected);
                    }
                }
            };

            if (hovered && ImGui::IsMouseDoubleClicked(0)) {
                activateAsset();
            }

            // Context menu (right-click)
            if (ImGui::BeginPopupContextItem("##AssetCtx")) {
                selectedAssetKey = e.key;
                const char* actionText = e.kind == AssetKind::Mesh     ? TR("Add to Scene", "Añadir a la escena")
                                         : e.kind == AssetKind::Prefab ? TR("Instantiate Prefab", "Instanciar prefab")
                                         : e.kind == AssetKind::Texture
                                             ? TR("Apply to Selected Object", "Aplicar al objeto seleccionado")
                                         : e.kind == AssetKind::Scene ? TR("Open Scene", "Abrir escena")
                                                                      : TR("Open Script", "Abrir script");
                if (ImGui::MenuItem(actionText))
                    activateAsset();
                if (e.key != "builtin:cube" &&
                    ImGui::MenuItem(TR("Show in File Manager", "Mostrar en el explorador"))) {
                    Zeal::Platform::RevealInFileManager(assets.Path(e.key));
                }
                ImGui::Separator();
                if (ImGui::MenuItem(TR("Refresh Assets", "Actualizar recursos"))) {
                    assets.Scan();
                    ClearThumbnails();
                }
                ImGui::EndPopup();
            }

            // Drag & Drop using unified typed GUID payload accepted by AssetField and Viewport
            if (ImGui::BeginDragDropSource()) {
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
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    ImGui::End();
}


namespace
{
    class ProjectPanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "Project"; }
        const char* Name() const override { return ZealUI::TR("Content Browser", "Navegador de Contenido"); }
        void Draw(Editor& editor, float) override { editor.DrawProjectPanel(&open); }
    };
}

std::unique_ptr<EditorPanel> CreateProjectPanel() { return std::make_unique<ProjectPanel>(); }