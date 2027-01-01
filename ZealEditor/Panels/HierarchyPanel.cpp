#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../UIEditorActions.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui_internal.h>

#include <algorithm>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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

    auto drawCreateMenuItems = [&](uint32_t parentId) {
        if (ImGui::MenuItem(TR("Empty Object", "Objeto vacío"))) CreateEmptyObject(parentId);
        if (ImGui::MenuItem(TR("CSG Group", "Grupo CSG"))) {
            const uint32_t gid = CreateNewCsgGroup();
            if (gid != 0) {
                if (parentId != 0) {
                    ReparentObject(gid, parentId);
                }
                csgState.enabled = true;
                csgState.activeGroupId = gid;
                csgState.selectedBrushId = 0;
                csgState.selectedFaceIndex = -1;
                SelectSingle(gid);
            }
        }
        if (ImGui::BeginMenu(TR("3D Primitives", "Primitivas 3D"))) {
            if (ImGui::MenuItem(TR("Cube", "Cubo"))) AddMesh("builtin:cube", {0, 0, 0}, parentId);
            if (ImGui::MenuItem(TR("Plane", "Plano"))) AddMesh("builtin:plane", {0, 0, 0}, parentId);
            if (ImGui::MenuItem(TR("Sphere", "Esfera"))) AddMesh("builtin:sphere", {0, 0, 0}, parentId);
            if (ImGui::MenuItem(TR("Cylinder", "Cilindro"))) AddMesh("builtin:cylinder", {0, 0, 0}, parentId);
            if (ImGui::MenuItem(TR("Capsule", "Cápsula"))) AddMesh("builtin:capsule", {0, 0, 0}, parentId);
            if (ImGui::MenuItem(TR("Ramp", "Rampa"))) AddMesh("builtin:ramp", {0, 0, 0}, parentId);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(TR("Camera", "Cámara"))) CreateCameraObject(parentId);
        if (parentId == 0 && ImGui::MenuItem(TR("Player FPS", "Jugador FPS"))) CreatePlayer();
        if (parentId == 0) {
            ImGui::Separator();
            if (ImGui::MenuItem(TR("Directional Light", "Luz direccional"))) CreateLight(LightType::Directional);
            if (ImGui::MenuItem(TR("Point Light", "Luz puntual"))) CreateLight(LightType::Point);
            if (ImGui::MenuItem(TR("Spot Light", "Foco (Spot)"))) CreateLight(LightType::Spot);
        }
        ImGui::Separator();
        DrawUICreateSubmenu(*this, parentId);
    };

    ImGui::SameLine(0.0f, 6.0f);
    if (RebelUI::Button(createLabel, {createW, ImGui::GetFrameHeight()}, RebelUI::Kind::Secondary, false,
                        RebelUI::Icon::Plus)) {
        ImGui::OpenPopup("CrearObjeto");
    }
    if (ImGui::BeginPopup("CrearObjeto")) {
        drawCreateMenuItems(0);
        ImGui::EndPopup();
    }
    ImGui::Spacing();

    // Pre-collect ancestors of the active object so we can auto-expand them when selected from Viewport
    std::unordered_set<uint32_t> expandAncestors;
    if (hierarchyScrollToActive && selection.Active() != 0) {
        const GameObject* cur = scene.Find(selection.Active());
        int guard = 0;
        while (cur != nullptr && cur->parent != 0 && guard++ < 64) {
            expandAncestors.insert(cur->parent);
            cur = scene.Find(cur->parent);
        }
    }

    ImGui::BeginChild("ObjectList", {0, 0});
    uint32_t duplicate = 0, remove = 0, reparent = 0, newParent = 0, savePrefabId = 0;
    uint32_t dropAssetTarget = 0;
    AssetDragPayload droppedAsset{};
    bool hasDroppedAsset = false;
    struct CsgBrushReorderPayload {
        uint32_t groupId = 0;
        int fromIndex = -1;
    };
    uint32_t csgReorderGroupId = 0;
    int csgReorderFrom = -1;
    int csgReorderTo = -1;
    std::vector<uint32_t> visibleOrder;
    visibleOrder.reserve(scene.objects.size());
    uint32_t shiftRangeTarget = 0;

    // Detect active asset drag anywhere for row drop feedback
    const ImGuiPayload* activeDrag = ImGui::GetDragDropPayload();
    const bool draggingAsset = activeDrag != nullptr && activeDrag->IsDataType(kAssetDragPayloadType) &&
                               activeDrag->DataSize == static_cast<int>(sizeof(AssetDragPayload));
    AssetKind draggingAssetKind = AssetKind::Mesh;
    if (draggingAsset) {
        draggingAssetKind = static_cast<const AssetDragPayload*>(activeDrag->Data)->kind;
    }
    const bool assetDroppableOnRow =
        draggingAsset && (draggingAssetKind == AssetKind::Material || draggingAssetKind == AssetKind::Texture ||
                          draggingAssetKind == AssetKind::Script);

    const float rowH = 26.0f;

    // Pre-index children once per frame (O(N) instead of O(N^2) per-row scan)
    const bool searching = hierarchyFilter[0] != 0;
    std::unordered_map<uint32_t, std::vector<std::size_t>> childrenByParent;
    if (!searching) {
        childrenByParent.reserve(scene.objects.size());
        for (std::size_t i = 0; i < scene.objects.size(); ++i) {
            childrenByParent[scene.objects[i].parent].push_back(i);
        }
    }

    std::function<void(uint32_t, int)> draw = [&](uint32_t parent, int depth) {
        std::vector<std::size_t> searchMatches;
        const std::vector<std::size_t>* indices = nullptr;
        if (searching) {
            if (parent != 0)
                return;
            for (std::size_t i = 0; i < scene.objects.size(); ++i) {
                if (Contains(scene.objects[i].name, hierarchyFilter))
                    searchMatches.push_back(i);
            }
            indices = &searchMatches;
        } else {
            const auto it = childrenByParent.find(parent);
            if (it == childrenByParent.end())
                return;
            indices = &it->second;
        }

        for (std::size_t objIdx : *indices) {
            GameObject& object = scene.objects[objIdx];
            visibleOrder.push_back(object.id);

            const bool hasChildren = !searching && childrenByParent.find(object.id) != childrenByParent.end();
            const bool hasCsgOps = !searching && object.csgGroup.has_value() && !object.csgGroup->operations.empty();
            const bool expandable = hasChildren || hasCsgOps;
            const bool isSelected = IsSelected(object.id);

            ImGui::PushID(static_cast<int>(object.id));
            auto* storage = ImGui::GetStateStorage();
            const ImGuiID openKey = ImGui::GetID("##TreeOpen");
            bool isOpen = storage->GetBool(openKey, true);
            if (expandAncestors.count(object.id) > 0 && !isOpen) {
                isOpen = true;
                storage->SetBool(openKey, true);
            }

            if (hierarchyScrollToActive && object.id == selection.Active()) {
                ImGui::SetScrollHereY(0.5f);
                hierarchyScrollToActive = false;
            }

            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowW = ImGui::GetContentRegionAvail().x;
            const ImVec2 rowMax{rowMin.x + rowW, rowMin.y + rowH};
            auto* drawList = ImGui::GetWindowDrawList();

            const float eyeAreaW = 28.0f;
            const float indent = depth * 14.0f;
            const auto lockOwner =
                (!playing && IsObjectLockedByOther(object.id)) ? CollabLockOwnerInfo(object.id) : std::nullopt;
            const bool csgLockedByOther =
                !playing && object.csgGroup.has_value() && IsCsgGroupLockedByOther(object.id);
            const std::string csgLockOwnerName =
                (!lockOwner && csgLockedByOther) ? CsgGroupLockOwnerName(object.id) : std::string();
            const bool anyLockedByOther = lockOwner.has_value() || csgLockedByOther;
            float lockBadgeW = 0.0f;
            if (lockOwner) {
                const ImVec2 ownerSz = ImGui::CalcTextSize(lockOwner->name.c_str());
                lockBadgeW = std::min(92.0f, ownerSz.x + 20.0f) + 4.0f;
            } else if (!csgLockOwnerName.empty()) {
                const ImVec2 ownerSz = ImGui::CalcTextSize(csgLockOwnerName.c_str());
                lockBadgeW = std::min(92.0f, ownerSz.x + 20.0f) + 4.0f;
            }
            const float csgBadgeW = object.csgGroup.has_value() ? 36.0f : 0.0f;

            // Inline F2 rename input box
            if (hierarchyRenamingId == object.id && !lockOwner) {
                ImGui::SetCursorScreenPos({rowMin.x + indent + 24.0f, rowMin.y + 2.0f});
                ImGui::SetNextItemWidth(std::max(80.0f, rowW - indent - eyeAreaW - 30.0f));
                if (hierarchyRenameFocus) {
                    ImGui::SetKeyboardFocusHere();
                    hierarchyRenameFocus = false;
                }
                const bool enterPressed = ImGui::InputText(
                    "##InlineRename", hierarchyRenameBuf, sizeof(hierarchyRenameBuf),
                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                const bool cancelled = ImGui::IsKeyPressed(ImGuiKey_Escape);
                const bool lostFocus = !ImGui::IsItemActive() && ImGui::IsItemDeactivated();
                if (cancelled) {
                    hierarchyRenamingId = 0;
                } else if (enterPressed || lostFocus) {
                    const std::string trimmed(hierarchyRenameBuf);
                    if (!trimmed.empty() && trimmed != object.name) {
                        const std::string beforeJson = Scene::EncodeObjectJson(object);
                        object.name = trimmed;
                        const std::string afterJson = Scene::EncodeObjectJson(object);
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({object.id, beforeJson, afterJson});
                        PushExecutedCommand(
                            std::make_unique<ModifyObjectsCommand>("Rename Object", std::move(deltas), 0ULL));
                        history.BreakMergeChain();
                        SendObjectToCollab(object.id);
                    }
                    hierarchyRenamingId = 0;
                }
                ImGui::SetCursorScreenPos({rowMin.x, rowMax.y});
                ImGui::Dummy({0.0f, 1.0f});
                if (hasChildren && isOpen) draw(object.id, depth + 1);
                ImGui::PopID();
                continue;
            }

            // Main row interactive hitbox excluding right-side eye icon
            ImGui::SetCursorScreenPos(rowMin);
            ImGui::InvisibleButton("##RowHit", {std::max(20.0f, rowW - eyeAreaW), rowH});
            const bool rowHovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(0)) {
                if (expandable && ImGui::GetIO().MousePos.x < rowMin.x + indent + 20.0f) {
                    isOpen = !isOpen;
                    storage->SetBool(openKey, isOpen);
                } else {
                    const ImGuiIO& io = ImGui::GetIO();
                    if (io.KeyShift && hierarchyLastClickedId != 0) {
                        shiftRangeTarget = object.id;
                    } else if (io.KeyCtrl) {
                        ToggleSelection(object.id);
                        hierarchyLastClickedId = object.id;
                    } else {
                        SelectSingle(object.id);
                        hierarchyLastClickedId = object.id;
                    }
                    if (object.csgGroup.has_value()) {
                        csgState.activeGroupId = object.id;
                        csgState.selectedBrushId = 0;
                        csgState.selectedFaceIndex = -1;
                    }
                    if (ImGui::IsMouseDoubleClicked(0))
                        FocusSelection();
                }
            }
            if (rowHovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                if (lockOwner) {
                    ImGui::SetTooltip("%s\n%s %s", object.name.c_str(), TR("Locked by", "Bloqueado por"),
                                      lockOwner->name.c_str());
                } else if (csgLockedByOther) {
                    ImGui::SetTooltip("%s\n%s %s", object.name.c_str(), TR("Locked by", "Bloqueado por"),
                                      csgLockOwnerName.empty() ? TR("another user", "otro usuario")
                                                               : csgLockOwnerName.c_str());
                } else {
                    ImGui::SetTooltip("%s\n%s", object.name.c_str(),
                                      TR("Double-click to frame. F2 to rename. Drag to reparent or drop assets.",
                                         "Doble clic para enfocar. F2 para renombrar. Arrastra para emparentar o soltar recursos."));
                }
            }

            // Drag & Drop source (reparent / drop into Project to create Prefab / drop into Script ObjectRef)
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
                if (assetDroppableOnRow) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetDragPayloadType)) {
                        if (payload->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
                            droppedAsset = *static_cast<const AssetDragPayload*>(payload->Data);
                            dropAssetTarget = object.id;
                            hasDroppedAsset = true;
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }

            // Right-click object context menu
            if (ImGui::BeginPopupContextItem("##ObjCtx")) {
                if (!IsSelected(object.id)) {
                    SelectSingle(object.id);
                }
                if (ImGui::MenuItem(TR("Frame Selection", "Enfocar selección"), "F"))
                    FocusSelection();
                ImGui::BeginDisabled(lockOwner.has_value());
                if (ImGui::MenuItem(TR("Rename", "Renombrar"), "F2")) {
                    hierarchyRenamingId = object.id;
                    Zeal::Platform::CopyString(hierarchyRenameBuf, object.name);
                    hierarchyRenameFocus = true;
                }
                if (ImGui::MenuItem(TR("Duplicate", "Duplicar"), "Ctrl+D"))
                    duplicate = object.id;
                if (ImGui::MenuItem(TR("Save as Prefab", "Guardar como prefab")))
                    savePrefabId = object.id;
                if (ImGui::BeginMenu(TR("Create Child", "Crear hijo"))) {
                    drawCreateMenuItems(object.id);
                    ImGui::EndMenu();
                }
                if (object.parent && ImGui::MenuItem(TR("Move to Root", "Mover a la raíz"))) {
                    reparent = object.id;
                    newParent = 0;
                }
                ImGui::Separator();
                if (ImGui::MenuItem(TR("Delete Object and Children", "Eliminar objeto e hijos"), "Del"))
                    remove = object.id;
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }

            // Row background + selection indicator + asset drop feedback
            if (isSelected) {
                drawList->AddRectFilled(rowMin, rowMax,
                                        ImGui::GetColorU32(rowHovered ? pal.accentSoftHover : pal.accentSoft), 4.0f);
                drawList->AddRectFilled(rowMin, {rowMin.x + 3.0f, rowMax.y}, ImGui::GetColorU32(pal.accent), 2.0f);
            } else if (rowHovered) {
                drawList->AddRectFilled(rowMin, rowMax, ImGui::GetColorU32(pal.bgCardHeader), 4.0f);
            }
            if (rowHovered && draggingAsset) {
                const ImU32 dropCol = assetDroppableOnRow ? IM_COL32(68, 224, 128, 255) : IM_COL32(238, 82, 83, 255);
                drawList->AddRect(rowMin, rowMax, dropCol, 4.0f, 0, 1.8f);
            }

            const float cy = rowMin.y + rowH * 0.5f;
            if (expandable) {
                const float ax = rowMin.x + indent + 11.0f;
                const ImU32 arrowCol = ImGui::GetColorU32(pal.textMuted);
                if (isOpen) {
                    drawList->AddTriangleFilled({ax - 3.5f, cy - 2.0f}, {ax + 3.5f, cy - 2.0f}, {ax, cy + 3.0f},
                                                arrowCol);
                } else {
                    drawList->AddTriangleFilled({ax - 2.0f, cy - 3.5f}, {ax + 3.0f, cy}, {ax - 2.0f, cy + 3.5f},
                                                arrowCol);
                }
            }

            RebelUI::Icon objIcon = RebelUI::Icon::Cube;
            ImVec4 iconTint = pal.textSecondary;
            if (object.csgGroup.has_value()) {
                objIcon = RebelUI::Icon::Cube;
                iconTint = {0.32f, 0.86f, 0.96f, 1.0f};
            } else if (object.player) {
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

            const float iconX = rowMin.x + indent + 26.0f;
            RebelUI::DrawIcon(*drawList, objIcon, {iconX, cy}, 13.0f, ImGui::GetColorU32(iconTint));

            const float nameX = iconX + 13.0f;
            const ImVec4 textCol = isSelected       ? ImVec4{1.0f, 1.0f, 1.0f, 1.0f}
                                   : object.visible ? pal.textPrimary
                                                    : pal.textMuted;
            const ImVec4 clip{nameX, rowMin.y, rowMax.x - eyeAreaW - lockBadgeW - csgBadgeW - 4.0f, rowMax.y};
            drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                              {nameX, cy - ImGui::GetTextLineHeight() * 0.5f}, ImGui::GetColorU32(textCol),
                              object.name.c_str(), nullptr, 0.0f, &clip);

            if (object.csgGroup.has_value()) {
                const float badgeH = 16.0f;
                const float badgeW = 30.0f;
                const ImVec2 cMin{rowMax.x - eyeAreaW - lockBadgeW - badgeW - 4.0f, cy - badgeH * 0.5f};
                const ImVec2 cMax{cMin.x + badgeW, cMin.y + badgeH};
                drawList->AddRectFilled(cMin, cMax, IM_COL32(48, 198, 226, 36), 4.0f);
                drawList->AddRect(cMin, cMax, IM_COL32(72, 214, 240, 180), 4.0f, 0, 1.0f);
                const float fSz = ImGui::GetFontSize() * 0.78f;
                const ImVec2 tSz = ImGui::GetFont()->CalcTextSizeA(fSz, FLT_MAX, 0.0f, "CSG");
                drawList->AddText(ImGui::GetFont(), fSz,
                                  {cMin.x + (badgeW - tSz.x) * 0.5f, cy - tSz.y * 0.5f},
                                  IM_COL32(138, 234, 250, 245), "CSG");
            }

            if (lockOwner || !csgLockOwnerName.empty()) {
                const float badgeW = lockBadgeW - 4.0f;
                const float badgeH = 18.0f;
                const ImVec2 bMin{rowMax.x - eyeAreaW - badgeW - 2.0f, cy - badgeH * 0.5f};
                const ImVec2 bMax{bMin.x + badgeW, bMin.y + badgeH};
                const glm::vec3 colRgb = lockOwner ? lockOwner->color : glm::vec3(0.95f, 0.62f, 0.24f);
                const std::string& ownerLabel = lockOwner ? lockOwner->name : csgLockOwnerName;
                const ImU32 peerCol = IM_COL32(static_cast<int>(colRgb.x * 255.0f),
                                               static_cast<int>(colRgb.y * 255.0f),
                                               static_cast<int>(colRgb.z * 255.0f), 255);
                const ImU32 pillBg = IM_COL32(static_cast<int>(colRgb.x * 255.0f),
                                              static_cast<int>(colRgb.y * 255.0f),
                                              static_cast<int>(colRgb.z * 255.0f), 42);
                drawList->AddRectFilled(bMin, bMax, pillBg, 4.0f);
                drawList->AddRect(bMin, bMax, peerCol, 4.0f, 0, 1.0f);
                drawList->AddCircleFilled({bMin.x + 7.5f, cy}, 3.0f, peerCol, 10);
                const ImVec4 bClip{bMin.x + 13.0f, bMin.y, bMax.x - 4.0f, bMax.y};
                const float fontSz = ImGui::GetFontSize() * 0.85f;
                drawList->AddText(ImGui::GetFont(), fontSz, {bMin.x + 13.5f, cy - fontSz * 0.5f},
                                  IM_COL32(238, 242, 248, 240), ownerLabel.c_str(), nullptr, 0.0f, &bClip);
            }

            // Right-aligned visibility Eye icon button
            ImGui::SetCursorScreenPos({rowMax.x - eyeAreaW + 2.0f, rowMin.y + 2.0f});
            ImGui::BeginDisabled(anyLockedByOther);
            ImGui::PushStyleColor(ImGuiCol_Text, object.visible ? pal.textSecondary : pal.textMuted);
            if (RebelUI::IconButton("##Vis", object.visible ? RebelUI::Icon::Eye : RebelUI::Icon::EyeOff,
                                    object.visible ? TR("Hide object", "Ocultar objeto")
                                                   : TR("Show object", "Mostrar objeto"),
                                    {22.0f, 22.0f}, RebelUI::Kind::Utility)) {
                ToggleObjectVisibility(object.id);
            }
            ImGui::PopStyleColor();
            ImGui::EndDisabled();

            ImGui::SetCursorScreenPos({rowMin.x, rowMax.y});
            ImGui::Dummy({0.0f, 1.0f});

            // CSG Group Brush Sub-Rows (in evaluation order) with Drag-and-Drop reordering
            if (hasCsgOps && isOpen) {
                const CsgBuildResult* csgBuild = GetCsgBuild(object.id);
                const float subRowH = 22.0f;
                const float subIndent = (depth + 1) * 14.0f + 12.0f;
                const auto& ops = object.csgGroup->operations;
                for (std::size_t bi = 0; bi < ops.size(); ++bi) {
                    const CsgBrush& brush = ops[bi];
                    ImGui::PushID(static_cast<int>(bi));
                    const ImVec2 subMin = ImGui::GetCursorScreenPos();
                    const float subW = ImGui::GetContentRegionAvail().x;
                    const ImVec2 subMax{subMin.x + subW, subMin.y + subRowH};
                    const bool brushSelected =
                        (csgState.activeGroupId == object.id && csgState.selectedBrushId == brush.brushId);

                    ImGui::InvisibleButton("##CsgBrushHit", {std::max(20.0f, subW), subRowH});
                    const bool subHovered = ImGui::IsItemHovered();
                    if (ImGui::IsItemClicked(0)) {
                        SelectSingle(object.id);
                        hierarchyLastClickedId = object.id;
                        csgState.activeGroupId = object.id;
                        csgState.selectedBrushId = brush.brushId;
                        csgState.selectedFaceIndex = -1;
                        csgState.selectionMode = CsgSelectionMode::Piece;
                        if (ImGui::IsMouseDoubleClicked(0)) {
                            FocusSelection();
                        }
                    }

                    // Drag-and-drop reorder within the same CSG group
                    if (!playing && !anyLockedByOther && ImGui::BeginDragDropSource()) {
                        CsgBrushReorderPayload payload{};
                        payload.groupId = object.id;
                        payload.fromIndex = static_cast<int>(bi);
                        ImGui::SetDragDropPayload("CSG_BRUSH_REORDER", &payload, sizeof(payload));
                        const char* prefix = "+ ";
                        if (brush.op == CsgOperation::Subtract) prefix = "\xE2\x88\x92 ";
                        else if (brush.op == CsgOperation::Intersect) prefix = "& ";
                        ImGui::Text("%s%s", prefix, brush.name.c_str());
                        ImGui::EndDragDropSource();
                    }
                    bool dropHoverValid = false;
                    if (!playing && !anyLockedByOther && ImGui::BeginDragDropTarget()) {
                        const ImGuiPayload* peek = ImGui::GetDragDropPayload();
                        if (peek && peek->IsDataType("CSG_BRUSH_REORDER") &&
                            peek->DataSize == static_cast<int>(sizeof(CsgBrushReorderPayload))) {
                            const auto* peekData = static_cast<const CsgBrushReorderPayload*>(peek->Data);
                            if (peekData->groupId == object.id && peekData->fromIndex != static_cast<int>(bi)) {
                                dropHoverValid = true;
                            }
                        }
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CSG_BRUSH_REORDER")) {
                            if (payload->DataSize == static_cast<int>(sizeof(CsgBrushReorderPayload))) {
                                const auto* data = static_cast<const CsgBrushReorderPayload*>(payload->Data);
                                if (data->groupId == object.id && data->fromIndex != static_cast<int>(bi)) {
                                    csgReorderGroupId = object.id;
                                    csgReorderFrom = data->fromIndex;
                                    csgReorderTo = static_cast<int>(bi);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }

                    if (brushSelected) {
                        drawList->AddRectFilled(subMin, subMax,
                                                ImGui::GetColorU32(subHovered ? pal.accentSoftHover : pal.accentSoft),
                                                3.0f);
                        drawList->AddRectFilled(subMin, {subMin.x + 2.5f, subMax.y},
                                                ImGui::GetColorU32(pal.accent), 1.5f);
                    } else if (subHovered) {
                        drawList->AddRectFilled(subMin, subMax, ImGui::GetColorU32(pal.bgCardHeader), 3.0f);
                    }
                    if (dropHoverValid) {
                        drawList->AddLine({subMin.x + subIndent, subMin.y + 1.0f},
                                          {subMax.x - 4.0f, subMin.y + 1.0f},
                                          ImGui::GetColorU32(pal.accentHover), 2.0f);
                    }

                    const float scy = subMin.y + subRowH * 0.5f;
                    const char* opSymbol = "+ ";
                    ImU32 opColor = IM_COL32(82, 224, 148, 255);
                    if (brush.op == CsgOperation::Subtract) {
                        opSymbol = "\xE2\x88\x92 ";
                        opColor = IM_COL32(246, 114, 96, 255);
                    } else if (brush.op == CsgOperation::Intersect) {
                        opSymbol = "& ";
                        opColor = IM_COL32(186, 134, 255, 255);
                    }

                    const char* shapeHint = nullptr;
                    if (brush.shape == CsgShape::Wedge) {
                        shapeHint = TR(" [Ramp]", " [Rampa]");
                    } else if (brush.shape == CsgShape::Stairs) {
                        shapeHint = TR(" [Stairs]", " [Escalera]");
                    } else if (brush.shape == CsgShape::Prism) {
                        shapeHint = TR(" [Prism]", " [Prisma]");
                    }

                    CsgBrushWarning warning = CsgBrushWarning::None;
                    if (csgBuild) {
                        const auto wit = csgBuild->warnings.find(brush.brushId);
                        if (wit != csgBuild->warnings.end()) {
                            warning = wit->second;
                        }
                    }

                    const float opX = subMin.x + subIndent;
                    const float fontSz = ImGui::GetFontSize() * 0.92f;
                    drawList->AddText(ImGui::GetFont(), fontSz, {opX, scy - fontSz * 0.5f}, opColor, opSymbol);
                    const float symW = ImGui::GetFont()->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, opSymbol).x;
                    const float warnW = (warning != CsgBrushWarning::None) ? 22.0f : 0.0f;
                    const ImVec4 subClip{opX + symW, subMin.y, subMax.x - warnW - 4.0f, subMax.y};
                    const ImVec4 brushTextCol = brushSelected ? ImVec4{1.0f, 1.0f, 1.0f, 1.0f} : pal.textSecondary;
                    drawList->AddText(ImGui::GetFont(), fontSz, {opX + symW, scy - fontSz * 0.5f},
                                      ImGui::GetColorU32(brushTextCol), brush.name.c_str(), nullptr, 0.0f, &subClip);
                    if (shapeHint != nullptr) {
                        const float nameW =
                            ImGui::GetFont()->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, brush.name.c_str()).x;
                        const float hintFontSz = fontSz * 0.92f;
                        drawList->AddText(ImGui::GetFont(), hintFontSz,
                                          {opX + symW + nameW, scy - hintFontSz * 0.5f},
                                          ImGui::GetColorU32(pal.textMuted), shapeHint, nullptr, 0.0f, &subClip);
                    }

                    if (warning != CsgBrushWarning::None) {
                        const ImVec2 wCenter{subMax.x - 13.0f, scy};
                        const ImU32 warnCol = (warning == CsgBrushWarning::MissingTarget)
                                                  ? IM_COL32(244, 96, 86, 255)
                                                  : IM_COL32(246, 182, 66, 255);
                        drawList->AddCircleFilled(wCenter, 7.0f, IM_COL32(28, 22, 18, 220), 14);
                        drawList->AddCircle(wCenter, 7.0f, warnCol, 14, 1.3f);
                        drawList->AddText(ImGui::GetFont(), fontSz * 0.9f, {wCenter.x - 2.2f, wCenter.y - fontSz * 0.45f},
                                          warnCol, "!");
                        if (subHovered) {
                            const char* warnTip =
                                (warning == CsgBrushWarning::MissingTarget)
                                    ? TR("Reference wall was deleted; cut is inactive.",
                                         "La pared de referencia fue eliminada; recorte inactivo.")
                                    : TR("Cut is ordered above its target wall in Hierarchy; cut is inactive.",
                                         "El recorte está por encima de su pared en la jerarquía; recorte inactivo.");
                            ImGui::SetTooltip("%s", warnTip);
                        }
                    } else if (subHovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                        ImGui::SetTooltip("%s\n%s", brush.name.c_str(),
                                          TR("Drag to reorder CSG operation. Double-click to frame.",
                                             "Arrastra para reordenar operación CSG. Doble clic para enfocar."));
                    }

                    ImGui::SetCursorScreenPos({subMin.x, subMax.y});
                    ImGui::Dummy({0.0f, 1.0f});
                    ImGui::PopID();
                }
            }

            if (hasChildren && isOpen) {
                draw(object.id, depth + 1);
            }
            ImGui::PopID();
        }
    };
    draw(0, 0);

    // Right-click on empty Hierarchy background -> Create GameObject menu
    if (ImGui::BeginPopupContextWindow("##HierarchyBgCtx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        drawCreateMenuItems(0);
        ImGui::EndPopup();
    }

    ImGui::EndChild();

    // Apply Shift+Click range selection across visible hierarchy rows
    if (shiftRangeTarget != 0 && hierarchyLastClickedId != 0) {
        auto itA = std::find(visibleOrder.begin(), visibleOrder.end(), hierarchyLastClickedId);
        auto itB = std::find(visibleOrder.begin(), visibleOrder.end(), shiftRangeTarget);
        if (itA != visibleOrder.end() && itB != visibleOrder.end()) {
            if (itA > itB) std::swap(itA, itB);
            std::vector<uint32_t> rangeIds(itA, itB + 1);
            selection.SetSelection(rangeIds, shiftRangeTarget);
        } else {
            SelectSingle(shiftRangeTarget);
            hierarchyLastClickedId = shiftRangeTarget;
        }
    }

    if (hasDroppedAsset && dropAssetTarget != 0) {
        const std::string token =
            (droppedAsset.guid[0] != '\0') ? std::string(droppedAsset.guid) : std::string(droppedAsset.key);
        if (droppedAsset.kind == AssetKind::Material) {
            if (AssignMaterialToObject(dropAssetTarget, 0, token)) {
                Notify("Material assigned", ToastKind::Success, 2.0f);
            }
        } else if (droppedAsset.kind == AssetKind::Texture) {
            if (AssignTextureToObject(dropAssetTarget, token)) {
                Notify("Texture assigned", ToastKind::Success, 2.0f);
            }
        } else if (droppedAsset.kind == AssetKind::Script) {
            AttachScriptToObject(dropAssetTarget, droppedAsset.key);
        }
    }

    if (duplicate) {
        SelectSingle(duplicate);
        DuplicateSelection();
    }
    if (savePrefabId) {
        SaveObjectAsPrefab(savePrefabId);
    }
    if (remove) {
        SelectSingle(remove);
        DeleteSelection();
    }
    if (reparent) {
        ReparentObject(reparent, newParent);
    }
    if (csgReorderGroupId != 0 && csgReorderFrom >= 0 && csgReorderTo >= 0 && csgReorderFrom != csgReorderTo) {
        if (GameObject* grpObj = scene.Find(csgReorderGroupId); grpObj && grpObj->csgGroup) {
            const int count = static_cast<int>(grpObj->csgGroup->operations.size());
            if (csgReorderFrom < count && csgReorderTo < count && BeginCsgGroupEditLease(csgReorderGroupId)) {
                const CsgGroupComponent before = *grpObj->csgGroup;
                CsgGroupComponent after = before;
                CsgBrush moved = std::move(after.operations[static_cast<std::size_t>(csgReorderFrom)]);
                after.operations.erase(after.operations.begin() + csgReorderFrom);
                after.operations.insert(after.operations.begin() + csgReorderTo, std::move(moved));
                CommitCsgGroupChange(csgReorderGroupId, before, after, "Reorder CSG Operation", true);
            }
        }
    }
    ImGui::End();
}

namespace {
class HierarchyPanel final : public EditorPanel {
public:
    const char* Id() const override { return "Hierarchy"; }
    const char* Name() const override { return ZealUI::TR("Hierarchy", "Jerarquía"); }
    bool DisableDuringPlay() const override { return true; }
    void Draw(Editor& editor, float) override { editor.DrawHierarchyPanel(&open); }
};
} // namespace

std::unique_ptr<EditorPanel> CreateHierarchyPanel() {
    return std::make_unique<HierarchyPanel>();
}
