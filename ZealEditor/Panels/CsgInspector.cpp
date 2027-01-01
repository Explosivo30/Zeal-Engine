#include "../Editor.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Csg.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>

namespace {

struct CsgInspectorEditSession {
    bool active = false;
    uint32_t groupId = 0;
    uint64_t brushId = 0;
    CsgGroupComponent beforeGroup;
};

CsgInspectorEditSession s_csgEditSession;

const char* CsgFaceDisplayName(int faceIndex, CsgShape shape, bool spanish) {
    switch (faceIndex) {
    case 0: return "+X";
    case 1: return "-X";
    case 2:
        if (shape == CsgShape::Stairs) return spanish ? "+Y / Pelda\xC3\xB1os" : "+Y / Treads";
        if (shape == CsgShape::Wedge) return spanish ? "+Y / Rampa" : "+Y / Slope";
        return "+Y";
    case 3: return "-Y";
    case 4:
        if (shape == CsgShape::Stairs) return spanish ? "+Z / Contrahuellas" : "+Z / Risers";
        return "+Z";
    case 5: return "-Z";
    default: return "?";
    }
}

bool IsDefaultFaceMaterial(const CsgFaceMaterial& fm) {
    return fm.material.empty() &&
           std::fabs(fm.uvScale.x - 1.0f) < 1e-5f &&
           std::fabs(fm.uvScale.y - 1.0f) < 1e-5f &&
           std::fabs(fm.uvOffset.x) < 1e-5f &&
           std::fabs(fm.uvOffset.y) < 1e-5f &&
           std::fabs(fm.uvRotationDeg) < 1e-5f;
}

} // namespace

void Editor::DrawCsgInspectorCard(GameObject* object, std::string& beforeObjectJson, bool& transformSent) {
    if (!object)
        return;

    using namespace ZealUI;
    const auto pal = BuildPalette();

    if (s_csgEditSession.active &&
        (playing || !object->csgGroup.has_value() || s_csgEditSession.groupId != object->id ||
         s_csgEditSession.brushId != csgState.selectedBrushId)) {
        EndCsgGroupEditLease(s_csgEditSession.groupId);
        s_csgEditSession.active = false;
    }

    // CSG Group & Brush Component Card
    if (!object->csgGroup.has_value())
        return;

    CsgGroupComponent& csg = *object->csgGroup;
    const bool csgLockedByOther = !playing && IsCsgGroupLockedByOther(object->id);
    const std::string csgLockOwner = csgLockedByOther ? CsgGroupLockOwnerName(object->id) : std::string();

    const auto card = RebelUI::BeginComponentCard("CsgGroup", TR("CSG Group", "Grupo CSG"),
                                                  RebelUI::Icon::Cube, nullptr, true, false, false);
    if (card.open) {
        if (csgLockedByOther) {
            const ImVec2 bMin = ImGui::GetCursorScreenPos();
            const float bW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
            const float bH = 24.0f;
            const ImVec2 bMax{bMin.x + bW, bMin.y + bH};
            auto* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(bMin, bMax, IM_COL32(238, 152, 52, 40), 4.0f);
            dl->AddRect(bMin, bMax, IM_COL32(246, 174, 68, 220), 4.0f, 0, 1.1f);
            const std::string lockMsg =
                std::string(TR("Locked by ", "Bloqueado por ")) +
                (csgLockOwner.empty() ? std::string(TR("another user", "otro usuario")) : csgLockOwner);
            dl->AddText({bMin.x + 8.0f, bMin.y + (bH - ImGui::GetTextLineHeight()) * 0.5f},
                        IM_COL32(255, 228, 182, 255), lockMsg.c_str());
            ImGui::Dummy({bW, bH});
            ImGui::Spacing();
        }

        ImGui::TextColored(pal.textMuted, "%s v%llu  |  %zu %s",
                           TR("Version", "Versión"),
                           static_cast<unsigned long long>(csg.version),
                           csg.operations.size(),
                           csg.operations.size() == 1 ? TR("operation", "operación")
                                                      : TR("operations", "operaciones"));

        ImGui::BeginDisabled(playing || csgLockedByOther);

        if (ImGui::BeginTable("##CsgGroupProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 118.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Auto-rebuild CSG", "Auto-rebuild CSG"));
            RebelUI::ToggleSwitch("##CsgAutoRebuildToggle", &csgState.autoRebuild);
            if (!csgState.autoRebuild) {
                ImGui::SameLine(0.0f, 8.0f);
                if (RebelUI::Button(TR("Rebuild", "Reconstruir"), {0.0f, 22.0f}, RebelUI::Kind::Secondary)) {
                    RebuildCsgGroup(object->id);
                }
            }
            ImGui::EndTable();
        }

        // Quick add buttons: + Pared / + Recorte
        {
            const float availW = ImGui::GetContentRegionAvail().x;
            const float btnW = std::max(60.0f, (availW - 6.0f) * 0.5f);
            if (RebelUI::Button(TR("+ Wall", "+ Pared"), {btnW, 24.0f}, RebelUI::Kind::Primary)) {
                if (BeginCsgGroupEditLease(object->id)) {
                    const CsgGroupComponent before = csg;
                    CsgGroupComponent after = before;
                    CsgBrush wall{};
                    wall.brushId = after.AllocateBrushId(CollabLocalPeerId());
                    wall.name = std::string(TR("Wall ", "Pared ")) + std::to_string(after.operations.size() + 1);
                    wall.op = CsgOperation::Add;
                    wall.shape = CsgShape::Box;
                    wall.size = {4.0f, 3.0f, 0.3f};
                    wall.localTransform.position = {0.0f, wall.size.y * 0.5f, 0.0f};
                    after.operations.push_back(wall);
                    CommitCsgGroupChange(object->id, before, after, "Add CSG Wall", true);
                    csgState.activeGroupId = object->id;
                    csgState.selectedBrushId = wall.brushId;
                    csgState.selectedFaceIndex = -1;
                    beforeObjectJson = Scene::EncodeObjectJson(*object);
                    transformSent = true;
                }
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("+ Cut", "+ Recorte"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                if (BeginCsgGroupEditLease(object->id)) {
                    const CsgGroupComponent before = csg;
                    CsgGroupComponent after = before;
                    uint64_t cutTargetBrushId = 0;
                    const CsgBrush* targetWall = after.FindBrush(csgState.selectedBrushId);
                    if (!targetWall || targetWall->op != CsgOperation::Add) {
                        targetWall = nullptr;
                        for (auto it = after.operations.rbegin(); it != after.operations.rend(); ++it) {
                            if (it->op == CsgOperation::Add) {
                                targetWall = &(*it);
                                break;
                            }
                        }
                    }
                    if (targetWall) {
                        cutTargetBrushId = targetWall->brushId;
                    }
                    CsgBrush cut{};
                    cut.brushId = after.AllocateBrushId(CollabLocalPeerId());
                    cut.name = std::string(TR("Cut ", "Recorte ")) + std::to_string(after.operations.size() + 1);
                    cut.op = CsgOperation::Subtract;
                    cut.shape = CsgShape::Box;
                    cut.depthMode = CsgCutDepthMode::Through;
                    cut.manualDepth = 0.15f;
                    cut.targetBrushId = cutTargetBrushId;
                    cut.targetFaceIndex = 4; // +Z face
                    cut.size = {1.0f, 2.1f, 0.4f};
                    if (targetWall) {
                        cut.localTransform = targetWall->localTransform;
                        cut.localTransform.position.y =
                            targetWall->localTransform.position.y - targetWall->size.y * 0.5f + cut.size.y * 0.5f;
                    } else {
                        cut.localTransform.position = {0.0f, cut.size.y * 0.5f, 0.0f};
                    }
                    after.operations.push_back(cut);
                    CommitCsgGroupChange(object->id, before, after, "Add CSG Cut", true);
                    csgState.activeGroupId = object->id;
                    csgState.selectedBrushId = cut.brushId;
                    csgState.selectedFaceIndex = -1;
                    beforeObjectJson = Scene::EncodeObjectJson(*object);
                    transformSent = true;
                }
            }
        }

        // Selected CSG Brush Editor
        int selectedIndex = -1;
        for (int bi = 0; bi < static_cast<int>(csg.operations.size()); ++bi) {
            if (csg.operations[static_cast<std::size_t>(bi)].brushId == csgState.selectedBrushId) {
                selectedIndex = bi;
                break;
            }
        }

        if (selectedIndex >= 0) {
            CsgBrush& brush = csg.operations[static_cast<std::size_t>(selectedIndex)];
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextColored(pal.accentHover, "%s", TR("CSG Brush", "Pieza CSG"));

            auto beginBrushContinuous = [&]() -> bool {
                if (playing || csgLockedByOther) return false;
                if (s_csgEditSession.active && s_csgEditSession.groupId == object->id &&
                    s_csgEditSession.brushId == brush.brushId) {
                    return true;
                }
                const CsgGroupComponent snap = csg;
                if (!BeginCsgGroupEditLease(object->id)) {
                    return false;
                }
                s_csgEditSession.active = true;
                s_csgEditSession.groupId = object->id;
                s_csgEditSession.brushId = brush.brushId;
                s_csgEditSession.beforeGroup = snap;
                return true;
            };

            auto finalizeBrushContinuous = [&](const char* label) {
                if (!s_csgEditSession.active || s_csgEditSession.groupId != object->id) return;
                const CsgGroupComponent after = csg;
                if (after != s_csgEditSession.beforeGroup) {
                    CommitCsgGroupChange(object->id, s_csgEditSession.beforeGroup, after, label, true);
                    beforeObjectJson = Scene::EncodeObjectJson(*object);
                    transformSent = true;
                } else {
                    EndCsgGroupEditLease(object->id);
                }
                s_csgEditSession.active = false;
            };

            auto handleWidgetLease = [&](bool edited, const char* label) {
                if (ImGui::IsItemActivated()) {
                    beginBrushContinuous();
                }
                if (edited && csgState.autoRebuild) {
                    RebuildCsgGroup(object->id);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    finalizeBrushContinuous(label);
                } else if (ImGui::IsItemDeactivated() && s_csgEditSession.active) {
                    finalizeBrushContinuous(label);
                }
            };

            if (ImGui::BeginTable("##CsgBrushProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                // Name
                RebelUI::PropertyLabel(TR("Name", "Nombre"));
                char brushNameBuf[128];
                Zeal::Platform::CopyString(brushNameBuf, brush.name);
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool nameEdited = ImGui::InputText("##CsgBrushName", brushNameBuf, sizeof(brushNameBuf));
                if (ImGui::IsItemActivated()) {
                    beginBrushContinuous();
                }
                if (nameEdited) {
                    brush.name = brushNameBuf;
                }
                if (ImGui::IsItemDeactivatedAfterEdit() || (ImGui::IsItemDeactivated() && s_csgEditSession.active)) {
                    finalizeBrushContinuous("Rename CSG Brush");
                }

                // Operation
                RebelUI::PropertyLabel(TR("Operation", "Operación"));
                int opIdx = 0;
                if (brush.op == CsgOperation::Subtract) opIdx = 1;
                else if (brush.op == CsgOperation::Intersect) opIdx = 2;
                const char* opItems = "Add (+)\0Subtract (\xE2\x88\x92)\0Intersect (&)\0";
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##CsgBrushOp", &opIdx, opItems)) {
                    CsgOperation nextOp = CsgOperation::Add;
                    if (opIdx == 1) nextOp = CsgOperation::Subtract;
                    else if (opIdx == 2) nextOp = CsgOperation::Intersect;
                    if (nextOp != brush.op && BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        brush.op = nextOp;
                        CommitCsgGroupChange(object->id, before, csg, "Change CSG Operation", true);
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }

                // Shape
                RebelUI::PropertyLabel(TR("Shape", "Forma"));
                int shapeIdx = static_cast<int>(brush.shape);
                if (shapeIdx < 0 || shapeIdx > 3) shapeIdx = 0;
                const char* shapeItems =
                    Preferences().language == EditorLanguage::Spanish
                        ? "Box (Caja)\0Ramp (Rampa)\0Stairs (Escalera)\0Prism (Prisma)\0"
                        : "Box\0Ramp\0Stairs\0Prism\0";
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##CsgBrushShape", &shapeIdx, shapeItems)) {
                    const CsgShape nextShape = static_cast<CsgShape>(shapeIdx);
                    if (nextShape != brush.shape && BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        brush.shape = nextShape;
                        CommitCsgGroupChange(object->id, before, csg, "Change CSG Shape", true);
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }

                // Stairs-specific step count & step height readout
                if (brush.shape == CsgShape::Stairs) {
                    RebelUI::PropertyLabel(TR("Steps", "Escalones"));
                    int steps = std::clamp(brush.stairSteps, 2, 64);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    const bool stepsEdited = ImGui::DragInt("##CsgStairSteps", &steps, 0.25f, 2, 64);
                    if (ImGui::IsItemActivated()) {
                        beginBrushContinuous();
                    }
                    if (stepsEdited) {
                        brush.stairSteps = std::clamp(steps, 2, 64);
                    }
                    handleWidgetLease(stepsEdited, "Edit CSG Stair Steps");

                    RebelUI::PropertyLabel(TR("Step Height", "Pelda\xC3\xB1o"));
                    const float stepH = brush.size.y / static_cast<float>(std::max(1, brush.stairSteps));
                    ImGui::TextColored(pal.textMuted, "%s: %.2f m", TR("Step", "Pelda\xC3\xB1o"), stepH);
                }

                // Per-Brush Default Material (.zealmat)
                RebelUI::PropertyLabel(TR("Material", "Material"));
                {
                    const AssetFieldContext matCtx = MakeAssetFieldContext();
                    AssetFieldOptions matOpts;
                    matOpts.allowClear = true;
                    matOpts.emptyLabel = TR("(Group Default)", "(Por defecto)");
                    std::string editedMat = brush.defaultMaterial;
                    if (DrawAssetField("##CsgBrushMat", AssetKind::Material, editedMat, matCtx, matOpts)) {
                        if (editedMat != brush.defaultMaterial && BeginCsgGroupEditLease(object->id)) {
                            const CsgGroupComponent before = csg;
                            brush.defaultMaterial = editedMat;
                            CommitCsgGroupChange(object->id, before, csg, "Set CSG Brush Material", true);
                            beforeObjectJson = Scene::EncodeObjectJson(*object);
                            transformSent = true;
                        }
                    }
                }

                // Local Position
                RebelUI::PropertyLabel(TR("Local Pos", "Pos. Local"));
                glm::vec3 pos = brush.localTransform.position;
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool posEdited = ImGui::DragFloat3("##CsgBrushPos", glm::value_ptr(pos), 0.02f, 0.0f, 0.0f, "%.3f");
                if (posEdited) {
                    brush.localTransform.position = pos;
                }
                handleWidgetLease(posEdited, "Move CSG Brush");

                // Local Rotation
                RebelUI::PropertyLabel(TR("Local Rot", "Rot. Local"));
                glm::vec3 rot = brush.localTransform.rotation;
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool rotEdited = ImGui::DragFloat3("##CsgBrushRot", glm::value_ptr(rot), 0.5f, 0.0f, 0.0f, "%.2f");
                if (rotEdited) {
                    brush.localTransform.rotation = rot;
                }
                handleWidgetLease(rotEdited, "Rotate CSG Brush");

                // Exact Measurements (Ancho X, Alto Y, Grosor Z)
                RebelUI::PropertyLabel(TR("Width X", "Ancho X"));
                float sx = brush.size.x;
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool sxEdited = ImGui::DragFloat("##CsgSizeX", &sx, 0.02f, 0.02f, 500.0f, "%.3f m");
                if (sxEdited) {
                    brush.size.x = std::max(0.02f, sx);
                }
                handleWidgetLease(sxEdited, "Resize CSG Brush");

                RebelUI::PropertyLabel(TR("Height Y", "Alto Y"));
                float sy = brush.size.y;
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool syEdited = ImGui::DragFloat("##CsgSizeY", &sy, 0.02f, 0.02f, 500.0f, "%.3f m");
                if (syEdited) {
                    brush.size.y = std::max(0.02f, sy);
                }
                handleWidgetLease(syEdited, "Resize CSG Brush");

                RebelUI::PropertyLabel(TR("Thickness Z", "Grosor Z"));
                float sz = brush.size.z;
                ImGui::SetNextItemWidth(-FLT_MIN);
                const bool szEdited = ImGui::DragFloat("##CsgSizeZ", &sz, 0.02f, 0.02f, 500.0f, "%.3f m");
                if (szEdited) {
                    brush.size.z = std::max(0.02f, sz);
                }
                handleWidgetLease(szEdited, "Resize CSG Brush");

                // Subtract-specific depth mode & resolved wall thickness
                if (brush.op == CsgOperation::Subtract) {
                    RebelUI::PropertyLabel(TR("Depth Mode", "Profundidad"));
                    int dmIdx = (brush.depthMode == CsgCutDepthMode::Manual) ? 1 : 0;
                    const char* dmItems = Preferences().language == EditorLanguage::Spanish
                                              ? "Atravesar (Through)\0Manual\0"
                                              : "Through\0Manual\0";
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##CsgDepthMode", &dmIdx, dmItems)) {
                        const CsgCutDepthMode nextMode =
                            (dmIdx == 1) ? CsgCutDepthMode::Manual : CsgCutDepthMode::Through;
                        if (nextMode != brush.depthMode && BeginCsgGroupEditLease(object->id)) {
                            const CsgGroupComponent before = csg;
                            brush.depthMode = nextMode;
                            CommitCsgGroupChange(object->id, before, csg, "Change CSG Cut Depth Mode", true);
                            beforeObjectJson = Scene::EncodeObjectJson(*object);
                            transformSent = true;
                        }
                    }

                    if (brush.depthMode == CsgCutDepthMode::Manual) {
                        RebelUI::PropertyLabel(TR("Cut Depth", "Prof. Corte"));
                        float depth = brush.manualDepth;
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        const bool depthEdited =
                            ImGui::DragFloat("##CsgManualDepth", &depth, 0.01f, 0.01f, 100.0f, "%.3f m");
                        if (depthEdited) {
                            brush.manualDepth = std::max(0.01f, depth);
                        }
                        handleWidgetLease(depthEdited, "Edit CSG Cut Depth");
                    }
                }

                ImGui::EndTable();
            }

            // Per-Face Material & UV Override when a face is selected in Viewport
            if (csgState.selectedFaceIndex >= 0) {
                const int faceIdx = csgState.selectedFaceIndex;
                const bool isEs = (Preferences().language == EditorLanguage::Spanish);
                const char* faceLabel = CsgFaceDisplayName(faceIdx, brush.shape, isEs);

                ImGui::Spacing();
                const ImVec2 hdrMin = ImGui::GetCursorScreenPos();
                const float hdrW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
                const float hdrH = 24.0f;
                auto* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(hdrMin, {hdrMin.x + hdrW, hdrMin.y + hdrH}, IM_COL32(58, 134, 255, 34), 4.0f);
                dl->AddRect(hdrMin, {hdrMin.x + hdrW, hdrMin.y + hdrH}, IM_COL32(94, 166, 255, 190), 4.0f, 0, 1.0f);
                char faceHeaderBuf[96];
                std::snprintf(faceHeaderBuf, sizeof(faceHeaderBuf),
                              TR("Face #%d (%s) \xE2\x80\x94 Material & UV", "Cara #%d (%s) \xE2\x80\x94 Material y UV"),
                              faceIdx, faceLabel);
                dl->AddText({hdrMin.x + 8.0f, hdrMin.y + (hdrH - ImGui::GetTextLineHeight()) * 0.5f},
                            ImGui::GetColorU32(pal.accentHover), faceHeaderBuf);
                ImGui::Dummy({hdrW, hdrH});
                ImGui::Spacing();

                const auto fmIt = brush.faceMaterials.find(faceIdx);
                CsgFaceMaterial faceMat = (fmIt != brush.faceMaterials.end()) ? fmIt->second : CsgFaceMaterial{};

                if (ImGui::BeginTable("##CsgFaceProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                    // Face Material (.zealmat)
                    RebelUI::PropertyLabel(TR("Material", "Material"));
                    {
                        const AssetFieldContext matCtx = MakeAssetFieldContext();
                        AssetFieldOptions matOpts;
                        matOpts.allowClear = true;
                        matOpts.emptyLabel = TR("(Brush Default)", "(Material de pieza)");
                        std::string editedFaceMat = faceMat.material;
                        if (DrawAssetField("##CsgFaceMat", AssetKind::Material, editedFaceMat, matCtx, matOpts)) {
                            if (editedFaceMat != faceMat.material && BeginCsgGroupEditLease(object->id)) {
                                const CsgGroupComponent before = csg;
                                faceMat.material = editedFaceMat;
                                if (IsDefaultFaceMaterial(faceMat)) {
                                    brush.faceMaterials.erase(faceIdx);
                                } else {
                                    brush.faceMaterials[faceIdx] = faceMat;
                                }
                                CommitCsgGroupChange(object->id, before, csg, "Set CSG Face Material", true);
                                beforeObjectJson = Scene::EncodeObjectJson(*object);
                                transformSent = true;
                            }
                        }
                        if (!faceMat.material.empty()) {
                            if (RebelUI::Button(TR("Use Brush Material", "Usar material de pieza"),
                                                {ImGui::GetContentRegionAvail().x, 20.0f}, RebelUI::Kind::Utility)) {
                                if (BeginCsgGroupEditLease(object->id)) {
                                    const CsgGroupComponent before = csg;
                                    faceMat.material.clear();
                                    if (IsDefaultFaceMaterial(faceMat)) {
                                        brush.faceMaterials.erase(faceIdx);
                                    } else {
                                        brush.faceMaterials[faceIdx] = faceMat;
                                    }
                                    CommitCsgGroupChange(object->id, before, csg, "Clear CSG Face Material", true);
                                    beforeObjectJson = Scene::EncodeObjectJson(*object);
                                    transformSent = true;
                                }
                            }
                        }
                    }

                    // UV Scale
                    RebelUI::PropertyLabel(TR("UV Scale", "UV Escala"));
                    glm::vec2 uvScale = faceMat.uvScale;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    const bool uvScaleEdited =
                        ImGui::DragFloat2("##CsgFaceUvScale", glm::value_ptr(uvScale), 0.05f, 0.01f, 100.0f, "%.2f");
                    if (ImGui::IsItemActivated()) {
                        beginBrushContinuous();
                    }
                    if (uvScaleEdited) {
                        faceMat.uvScale = glm::max(uvScale, glm::vec2(0.01f));
                        if (IsDefaultFaceMaterial(faceMat)) {
                            brush.faceMaterials.erase(faceIdx);
                        } else {
                            brush.faceMaterials[faceIdx] = faceMat;
                        }
                    }
                    handleWidgetLease(uvScaleEdited, "Edit CSG Face UV Scale");

                    // UV Offset
                    RebelUI::PropertyLabel(TR("UV Offset", "UV Offset"));
                    glm::vec2 uvOffset = faceMat.uvOffset;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    const bool uvOffsetEdited =
                        ImGui::DragFloat2("##CsgFaceUvOffset", glm::value_ptr(uvOffset), 0.05f, -1000.0f, 1000.0f, "%.2f");
                    if (ImGui::IsItemActivated()) {
                        beginBrushContinuous();
                    }
                    if (uvOffsetEdited) {
                        faceMat.uvOffset = uvOffset;
                        if (IsDefaultFaceMaterial(faceMat)) {
                            brush.faceMaterials.erase(faceIdx);
                        } else {
                            brush.faceMaterials[faceIdx] = faceMat;
                        }
                    }
                    handleWidgetLease(uvOffsetEdited, "Edit CSG Face UV Offset");

                    // UV Rotation (degrees)
                    RebelUI::PropertyLabel(TR("UV Rotation", "UV Rotaci\xC3\xB3n"));
                    float uvRot = faceMat.uvRotationDeg;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    const bool uvRotEdited =
                        ImGui::DragFloat("##CsgFaceUvRot", &uvRot, 1.0f, -360.0f, 360.0f, "%.1f\xC2\xB0");
                    if (ImGui::IsItemActivated()) {
                        beginBrushContinuous();
                    }
                    if (uvRotEdited) {
                        faceMat.uvRotationDeg = uvRot;
                        if (IsDefaultFaceMaterial(faceMat)) {
                            brush.faceMaterials.erase(faceIdx);
                        } else {
                            brush.faceMaterials[faceIdx] = faceMat;
                        }
                    }
                    handleWidgetLease(uvRotEdited, "Edit CSG Face UV Rotation");

                    ImGui::EndTable();
                }
            }

            // Subtract status readouts & warnings
            if (brush.op == CsgOperation::Subtract) {
                const CsgBuildResult* build = GetCsgBuild(object->id);
                bool hasResolved = false;
                float wallThickness = 0.0f;
                CsgBrushWarning warning = CsgBrushWarning::None;
                if (build) {
                    const auto dit = build->resolvedDepths.find(brush.brushId);
                    if (dit != build->resolvedDepths.end()) {
                        hasResolved = true;
                        wallThickness = dit->second;
                    }
                    const auto wit = build->warnings.find(brush.brushId);
                    if (wit != build->warnings.end()) {
                        warning = wit->second;
                    }
                }

                if (brush.depthMode == CsgCutDepthMode::Manual && hasResolved) {
                    const float remaining = std::max(0.0f, wallThickness - brush.manualDepth);
                    ImGui::TextColored(pal.textSecondary, "%s: %.2f m  \xC2\xB7  %s: %.2f m",
                                       TR("Wall", "Pared"), wallThickness,
                                       TR("Remaining", "Restante"), remaining);
                } else if (brush.depthMode == CsgCutDepthMode::Through && brush.targetBrushId != 0) {
                    const CsgBrush* target = csg.FindBrush(brush.targetBrushId);
                    if (target && hasResolved) {
                        ImGui::TextColored(pal.textSecondary, "%s: %s (%.2f m)",
                                           TR("Target Wall", "Pared destino"),
                                           target->name.c_str(), wallThickness);
                    }
                }

                if (warning != CsgBrushWarning::None) {
                    const char* warnText =
                        (warning == CsgBrushWarning::MissingTarget)
                            ? TR("Reference wall was deleted; cut is inactive.",
                                 "La pared de referencia fue eliminada; recorte inactivo.")
                            : TR("Cut is ordered above its wall in Hierarchy; cut is inactive.",
                                 "El recorte está por encima de su pared en la jerarquía; recorte inactivo.");
                    const ImU32 borderCol = (warning == CsgBrushWarning::MissingTarget)
                                                ? IM_COL32(238, 88, 80, 235)
                                                : IM_COL32(246, 178, 62, 235);
                    const ImU32 bgCol = (warning == CsgBrushWarning::MissingTarget)
                                            ? IM_COL32(238, 88, 80, 38)
                                            : IM_COL32(246, 178, 62, 38);
                    const ImVec2 wMin = ImGui::GetCursorScreenPos();
                    const float wW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
                    const ImVec2 txtSz = ImGui::CalcTextSize(warnText, nullptr, false, std::max(40.0f, wW - 16.0f));
                    const float wH = txtSz.y + 12.0f;
                    auto* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(wMin, {wMin.x + wW, wMin.y + wH}, bgCol, 4.0f);
                    dl->AddRect(wMin, {wMin.x + wW, wMin.y + wH}, borderCol, 4.0f, 0, 1.1f);
                    ImGui::SetCursorScreenPos({wMin.x + 8.0f, wMin.y + 6.0f});
                    ImGui::PushTextWrapPos(wMin.x + wW - 8.0f);
                    ImGui::TextColored(warning == CsgBrushWarning::MissingTarget
                                           ? ImVec4{1.0f, 0.72f, 0.70f, 1.0f}
                                           : ImVec4{1.0f, 0.86f, 0.58f, 1.0f},
                                       "%s", warnText);
                    ImGui::PopTextWrapPos();
                    ImGui::SetCursorScreenPos({wMin.x, wMin.y + wH + 4.0f});
                }
            }

            // Brush action buttons: Subir, Bajar, Duplicar, Eliminar
            ImGui::Spacing();
            {
                const int opCount = static_cast<int>(csg.operations.size());
                const float availW = ImGui::GetContentRegionAvail().x;
                const float qBtnW = std::max(36.0f, (availW - 12.0f) * 0.25f);

                ImGui::BeginDisabled(selectedIndex <= 0);
                if (RebelUI::Button(TR("Up", "Subir"), {qBtnW, 22.0f}, RebelUI::Kind::Utility)) {
                    if (BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        CsgGroupComponent after = before;
                        std::swap(after.operations[static_cast<std::size_t>(selectedIndex)],
                                  after.operations[static_cast<std::size_t>(selectedIndex - 1)]);
                        CommitCsgGroupChange(object->id, before, after, "Reorder CSG Brush Up", true);
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }
                ImGui::EndDisabled();

                ImGui::SameLine(0.0f, 4.0f);
                ImGui::BeginDisabled(selectedIndex >= opCount - 1);
                if (RebelUI::Button(TR("Down", "Bajar"), {qBtnW, 22.0f}, RebelUI::Kind::Utility)) {
                    if (BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        CsgGroupComponent after = before;
                        std::swap(after.operations[static_cast<std::size_t>(selectedIndex)],
                                  after.operations[static_cast<std::size_t>(selectedIndex + 1)]);
                        CommitCsgGroupChange(object->id, before, after, "Reorder CSG Brush Down", true);
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }
                ImGui::EndDisabled();

                ImGui::SameLine(0.0f, 4.0f);
                if (RebelUI::Button(TR("Duplicate", "Duplicar"), {qBtnW, 22.0f}, RebelUI::Kind::Secondary)) {
                    if (BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        CsgGroupComponent after = before;
                        CsgBrush copy = after.operations[static_cast<std::size_t>(selectedIndex)];
                        copy.brushId = after.AllocateBrushId(CollabLocalPeerId());
                        copy.name += " Copy";
                        copy.localTransform.position.x += 0.5f;
                        after.operations.insert(after.operations.begin() + selectedIndex + 1, copy);
                        CommitCsgGroupChange(object->id, before, after, "Duplicate CSG Brush", true);
                        csgState.selectedBrushId = copy.brushId;
                        csgState.selectedFaceIndex = -1;
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }

                ImGui::SameLine(0.0f, 4.0f);
                if (RebelUI::Button(TR("Delete", "Eliminar"), {qBtnW, 22.0f}, RebelUI::Kind::Destructive)) {
                    if (BeginCsgGroupEditLease(object->id)) {
                        const CsgGroupComponent before = csg;
                        CsgGroupComponent after = before;
                        after.operations.erase(after.operations.begin() + selectedIndex);
                        CommitCsgGroupChange(object->id, before, after, "Delete CSG Brush", true);
                        csgState.selectedBrushId = 0;
                        csgState.selectedFaceIndex = -1;
                        beforeObjectJson = Scene::EncodeObjectJson(*object);
                        transformSent = true;
                    }
                }
            }
        } else {
            ImGui::Spacing();
            ImGui::TextColored(pal.textMuted, "%s",
                               TR("Select a brush in the Viewport or Hierarchy to edit its measurements.",
                                  "Selecciona una pieza en la Escena o Jerarquía para editar sus medidas."));
        }

        ImGui::EndDisabled();
        RebelUI::EndComponentCard();
    }
}
