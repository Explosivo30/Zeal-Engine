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
void Editor::DrawHierarchyPanel(bool* pOpen) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    const std::string title = PanelTitle("Hierarchy", "Jerarquía", "Hierarchy");
    ImGui::Begin(title.c_str(), pOpen);

    // Search + Create on one crisp row
    const char* createLabel = TR("Create", "Crear");
    const float createW = ImGui::CalcTextSize(createLabel).x + 32.0f;
    const float searchW = std::max(60.0f, ImGui::GetContentRegionAvail().x - createW - 6.0f);
    const ImVec2 searchPos = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(searchW);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {24.0f, 5.0f});
    ImGui::InputTextWithHint("##HierarchyFilter", TR("Search objects...", "Buscar objetos..."), hierarchyFilter,
                             sizeof(hierarchyFilter));
    ImGui::PopStyleVar();
    RebelUI::DrawIcon(*ImGui::GetWindowDrawList(), RebelUI::Icon::Search,
                      {searchPos.x + 12.0f, searchPos.y + ImGui::GetFrameHeight() * 0.5f}, 12.0f,
                      ImGui::GetColorU32(pal.textMuted));

    ImGui::SameLine(0.0f, 6.0f);
    if (RebelUI::Button(createLabel, {createW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary, false,
                        RebelUI::Icon::Plus)) {
        ImGui::OpenPopup("CrearObjeto");
    }
    if (ImGui::BeginPopup("CrearObjeto")) {
        if (ImGui::MenuItem(TR("Cube", "Cubo"))) {
            Remember();
            AddMesh("builtin:cube", {0, 0, 0});
        }
        if (ImGui::MenuItem(TR("Player FPS", "Jugador FPS")))
            CreatePlayer();
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Directional Light", "Luz direccional")))
            CreateLight(LightType::Directional);
        if (ImGui::MenuItem(TR("Point Light", "Luz puntual")))
            CreateLight(LightType::Point);
        if (ImGui::MenuItem(TR("Spot Light", "Foco (Spot)")))
            CreateLight(LightType::Spot);
        ImGui::Separator();
        if (ImGui::MenuItem(TR("Empty Object", "Objeto vacío"))) {
            Remember();
            GameObject o;
            o.name = "Empty Object";
            o.mesh.clear();
            selected = scene.Add(o);
            SendObjectToCollab(selected);
        }
        ImGui::EndPopup();
    }
    ImGui::Spacing();

    ImGui::BeginChild("ObjectList", {0, 0});
    uint32_t duplicate = 0, remove = 0, reparent = 0, newParent = 0;
    const float rowH = 26.0f;

    std::function<void(uint32_t, int)> draw = [&](uint32_t parent, int depth) {
        for (auto& object : scene.objects) {
            const bool searching = hierarchyFilter[0] != 0;
            if (searching ? !Contains(object.name, hierarchyFilter) : object.parent != parent)
                continue;
            const bool hasChildren =
                !searching && std::any_of(scene.objects.begin(), scene.objects.end(), [&](const GameObject& child) {
                    return child.parent == object.id;
                });
            const bool isSelected = IsSelected(object.id);

            ImGui::PushID(static_cast<int>(object.id));
            auto* storage = ImGui::GetStateStorage();
            const ImGuiID openKey = ImGui::GetID("##TreeOpen");
            bool isOpen = storage->GetBool(openKey, true);

            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowW = ImGui::GetContentRegionAvail().x;
            const ImVec2 rowMax{rowMin.x + rowW, rowMin.y + rowH};
            auto* drawList = ImGui::GetWindowDrawList();

            const float eyeAreaW = 28.0f;
            const float indent = depth * 14.0f;
            const auto lockOwner =
                (!playing && IsObjectLockedByOther(object.id)) ? CollabLockOwnerInfo(object.id) : std::nullopt;
            float lockBadgeW = 0.0f;
            if (lockOwner) {
                const ImVec2 ownerSz = ImGui::CalcTextSize(lockOwner->name.c_str());
                lockBadgeW = std::min(92.0f, ownerSz.x + 20.0f) + 4.0f;
            }

            // Main row interactive hitbox exclud right-side eye icon
            ImGui::SetCursorScreenPos(rowMin);
            ImGui::InvisibleButton("##RowHit", {std::max(20.0f, rowW - eyeAreaW), rowH});
            const bool rowHovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(0)) {
                // Clicking arrow toggles expand/collapse
                if (hasChildren && ImGui::GetIO().MousePos.x < rowMin.x + indent + 20.0f) {
                    isOpen = !isOpen;
                    storage->SetBool(openKey, isOpen);
                } else {
                    if (ImGui::GetIO().KeyCtrl) {
                        ToggleSelection(object.id);
                    } else {
                        SelectSingle(object.id);
                    }
                    if (ImGui::IsMouseDoubleClicked(0))
                        FocusSelection();
                }
            }
            if (rowHovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                if (lockOwner) {
                    ImGui::SetTooltip("%s\n%s %s", object.name.c_str(), TR("Locked by", "Bloqueado por"),
                                      lockOwner->name.c_str());
                } else {
                    ImGui::SetTooltip("%s\n%s", object.name.c_str(),
                                      TR("Double-click to frame. Drag to reparent.",
                                         "Doble clic para enfocar. Arrastra para emparentar."));
                }
            }

            // Drag & Drop for reparenting (disabled if locked by another peer)
            if (!lockOwner && ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("ENGINE_OBJECT", &object.id, sizeof(object.id));
                ImGui::TextUnformatted(object.name.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const auto* payload = ImGui::AcceptDragDropPayload("ENGINE_OBJECT")) {
                    reparent = *static_cast<const uint32_t*>(payload->Data);
                    newParent = object.id;
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::BeginPopupContextItem("##ObjCtx")) {
                selected = object.id;
                if (ImGui::MenuItem(TR("Frame Selection", "Enfocar selección")))
                    FocusSelection();
                ImGui::BeginDisabled(lockOwner.has_value());
                if (ImGui::MenuItem(TR("Duplicate", "Duplicar")))
                    duplicate = object.id;
                if (ImGui::MenuItem(TR("Delete Object and Children", "Eliminar objeto e hijos")))
                    remove = object.id;
                if (object.parent && ImGui::MenuItem(TR("Move to Root", "Mover a la raíz"))) {
                    reparent = object.id;
                    newParent = 0;
                }
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }

            // Row background + crimson left selection indicator
            if (isSelected) {
                drawList->AddRectFilled(rowMin, rowMax,
                                        ImGui::GetColorU32(rowHovered ? pal.accentSoftHover : pal.accentSoft), 4.0f);
                drawList->AddRectFilled(rowMin, {rowMin.x + 3.0f, rowMax.y}, ImGui::GetColorU32(pal.accent), 2.0f);
            } else if (rowHovered) {
                drawList->AddRectFilled(rowMin, rowMax, ImGui::GetColorU32(pal.bgCardHeader), 4.0f);
            }

            // Expand/Collapse caret
            const float cy = rowMin.y + rowH * 0.5f;
            if (hasChildren) {
                const float ax = rowMin.x + indent + 10.0f;
                const ImU32 caretCol = ImGui::GetColorU32(pal.textMuted);
                if (isOpen) {
                    drawList->AddTriangleFilled({ax - 3.5f, cy - 2.0f}, {ax + 3.5f, cy - 2.0f}, {ax, cy + 2.5f},
                                                caretCol);
                } else {
                    drawList->AddTriangleFilled({ax - 2.0f, cy - 3.5f}, {ax + 2.5f, cy}, {ax - 2.0f, cy + 3.5f},
                                                caretCol);
                }
            }

            // Object type icon
            RebelUI::Icon objIcon = RebelUI::Icon::Cube;
            ImVec4 iconTint = pal.textSecondary;
            if (object.player) {
                objIcon = RebelUI::Icon::Player;
                iconTint = {0.42f, 0.85f, 0.65f, 1.0f};
            } else if (object.camera) {
                objIcon = RebelUI::Icon::Camera;
                iconTint = {0.42f, 0.76f, 0.96f, 1.0f};
            } else if (object.light) {
                objIcon = RebelUI::Icon::Light;
                iconTint = {0.98f, 0.82f, 0.36f, 1.0f};
            } else if (object.mesh.empty()) {
                objIcon = RebelUI::Icon::Empty;
                iconTint = pal.textMuted;
            }
            if (!object.visible)
                iconTint.w *= 0.45f;

            const float iconX = rowMin.x + indent + 24.0f;
            RebelUI::DrawIcon(*drawList, objIcon, {iconX, cy}, 13.0f, ImGui::GetColorU32(iconTint));

            // Object name (clipped cleanly before lock badge & eye button)
            ImVec4 textCol = isSelected       ? ImVec4{1.0f, 1.0f, 1.0f, 1.0f}
                             : object.visible ? pal.textPrimary
                                              : pal.textMuted;
            const ImVec2 nameSize = ImGui::CalcTextSize(object.name.c_str());
            const ImVec4 textClip{iconX + 12.0f, rowMin.y, rowMax.x - eyeAreaW - lockBadgeW - 4.0f, rowMax.y};
            drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {iconX + 13.0f, cy - nameSize.y * 0.5f},
                              ImGui::GetColorU32(textCol), object.name.c_str(), nullptr, 0.0f, &textClip);

            // Collab remote lock badge pill (if locked by another peer)
            if (lockOwner) {
                const float badgeW = lockBadgeW - 4.0f;
                const float badgeH = 18.0f;
                const ImVec2 bMin{rowMax.x - eyeAreaW - badgeW - 2.0f, cy - badgeH * 0.5f};
                const ImVec2 bMax{bMin.x + badgeW, bMin.y + badgeH};
                const ImU32 peerCol = IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f),
                                               static_cast<int>(lockOwner->color.y * 255.0f),
                                               static_cast<int>(lockOwner->color.z * 255.0f), 255);
                const ImU32 pillBg = IM_COL32(static_cast<int>(lockOwner->color.x * 255.0f),
                                              static_cast<int>(lockOwner->color.y * 255.0f),
                                              static_cast<int>(lockOwner->color.z * 255.0f), 42);
                drawList->AddRectFilled(bMin, bMax, pillBg, 4.0f);
                drawList->AddRect(bMin, bMax, peerCol, 4.0f, 0, 1.0f);
                drawList->AddCircleFilled({bMin.x + 7.5f, cy}, 3.0f, peerCol, 10);
                const ImVec4 bClip{bMin.x + 13.0f, bMin.y, bMax.x - 4.0f, bMax.y};
                const float fontSz = ImGui::GetFontSize() * 0.85f;
                drawList->AddText(ImGui::GetFont(), fontSz, {bMin.x + 13.5f, cy - fontSz * 0.5f},
                                  IM_COL32(238, 242, 248, 240), lockOwner->name.c_str(), nullptr, 0.0f, &bClip);
            }

            // Right-aligned visibility Eye icon button
            ImGui::SetCursorScreenPos({rowMax.x - eyeAreaW + 2.0f, rowMin.y + 2.0f});
            ImGui::BeginDisabled(lockOwner.has_value());
            ImGui::PushStyleColor(ImGuiCol_Text, object.visible ? pal.textSecondary : pal.textMuted);
            if (RebelUI::IconButton("##Vis", object.visible ? RebelUI::Icon::Eye : RebelUI::Icon::EyeOff,
                                    object.visible ? TR("Hide object", "Ocultar objeto")
                                                   : TR("Show object", "Mostrar objeto"),
                                    {22.0f, 22.0f}, RebelUI::Kind::Utility)) {
                Remember();
                object.visible = !object.visible;
                SendObjectToCollab(object.id);
            }
            ImGui::PopStyleColor();
            ImGui::EndDisabled();

            ImGui::SetCursorScreenPos({rowMin.x, rowMax.y});
            ImGui::Dummy({0.0f, 1.0f});
            if (hasChildren && isOpen) {
                draw(object.id, depth + 1);
            }
            ImGui::PopID();
        }
    };
    draw(0, 0);
    ImGui::EndChild();

    if (duplicate) {
        selected = duplicate;
        DuplicateSelection();
    }
    if (remove) {
        selected = remove;
        DeleteSelection();
    }
    if (reparent) {
        if (IsObjectLockedByOther(reparent)) {
            const auto owner = CollabLockOwnerInfo(reparent);
            Log("Collab: cannot reparent — locked by " + (owner ? owner->name : std::string("another user")) + ".");
        } else {
            Scene candidate = scene;
            if (candidate.SetParent(reparent, newParent)) {
                Remember();
                scene = std::move(candidate);
                SendObjectToCollab(reparent);
            } else
                Log("Cannot keep the world transform under this parent.");
        }
    }
    ImGui::End();
}


namespace
{
    class HierarchyPanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "Hierarchy"; }
        const char* Name() const override { return ZealUI::TR("Hierarchy", "Jerarquía"); }
        bool DisableDuringPlay() const override { return true; }
        void Draw(Editor& editor, float) override { editor.DrawHierarchyPanel(&open); }
    };
}

std::unique_ptr<EditorPanel> CreateHierarchyPanel() { return std::make_unique<HierarchyPanel>(); }