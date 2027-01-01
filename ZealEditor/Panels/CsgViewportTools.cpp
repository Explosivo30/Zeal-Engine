#include "../Editor.h"
#include "../RebelUI.h"
#include "../EditCommand.h"
#include "../../EngineRuntimeZeal/Csg.h"

#include <imgui.h>
#include <ImGuizmo.h>
#include <gtc/matrix_transform.hpp>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

struct ViewportCsgGestureState {
    // Base -> Height gesture (Wall / Ramp / Stairs): 0=idle, 1=dragging base, 2=adjusting height
    int wallPhase = 0;
    uint32_t groupId = 0;
    float baseY = 0.0f;
    glm::vec3 startLocal{0.0f};
    glm::vec3 endLocal{0.0f};
    float height = 3.0f;
    int shapeYawStep = 0; // 0, 1, 2, 3 -> 0, 90, 180, 270 deg ascent direction for Ramp & Stairs
    int stairSteps = 8;
    float heightAnchorParam = 0.0f;
    glm::vec3 heightAxisOriginWorld{0.0f};
    ImVec2 lastHeightMousePos{0.0f, 0.0f};
    CsgGroupComponent beforeGroup;

    // Cut gesture: 0=idle, 1=dragging rect on face, 2=adjust/confirm
    int cutPhase = 0;
    uint64_t targetBrushId = 0;
    int targetFaceIndex = -1;
    glm::vec3 faceCenterLocal{0.0f};
    glm::vec3 faceNormalLocal{0.0f, 0.0f, 1.0f};
    glm::vec3 faceULocal{1.0f, 0.0f, 0.0f};
    glm::vec3 faceVLocal{0.0f, 1.0f, 0.0f};
    float targetWallThickness = 0.3f;
    float uStart = 0.0f;
    float vStart = 0.0f;
    float uEnd = 0.0f;
    float vEnd = 0.0f;
    bool cutManualDepth = false;
    float cutDepth = 0.15f;

    // Piece Gizmo drag state (moving/rotating/scaling an individual CsgBrush in 1 Piece mode)
    bool pieceGizmoUsing = false;
    uint32_t pieceGizmoGroupId = 0;
    uint64_t pieceGizmoBrushId = 0;
    CsgGroupComponent pieceGizmoBeforeGroup;

    // Face Push/Pull handle drag
    bool faceDragging = false;
    uint32_t faceGroupId = 0;
    uint64_t faceBrushId = 0;
    int faceIndex = -1;
    glm::vec3 faceAxisOriginWorld{0.0f};
    glm::vec3 faceAxisDirWorld{0.0f, 1.0f, 0.0f};
    float faceStartParam = 0.0f;
    float faceAxisScale = 1.0f;
    glm::vec3 faceStartSize{1.0f};
    glm::vec3 faceStartPos{0.0f};
    glm::vec3 faceLocalNormal{0.0f, 0.0f, 1.0f};
    int faceLocalAxis = 0;
    CsgGroupComponent faceBeforeGroup;
};

ViewportCsgGestureState& GetViewportCsgState() {
    static ViewportCsgGestureState state;
    return state;
}

bool IsBaseHeightCsgTool(CsgToolMode tool) {
    return tool == CsgToolMode::Wall || tool == CsgToolMode::Ramp || tool == CsgToolMode::Stairs;
}

float SnapCsgCoord(float value, bool snapEnabled, float snapStep) {
    const float step = snapEnabled ? std::max(0.05f, snapStep) : 0.05f;
    return std::round(value / step) * step;
}

bool ProjectWorldToScreen(const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                          const glm::vec3& worldPos, ImVec2& outScreen) {
    const glm::vec4 clip = vp * glm::vec4(worldPos, 1.0f);
    if (clip.w <= 0.0001f) return false;
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
    outScreen = {
        origin.x + (ndc.x + 1.0f) * 0.5f * size.x,
        origin.y + (1.0f - ndc.y) * 0.5f * size.y
    };
    return true;
}

void DrawClippedLine3D(ImDrawList* draw, const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                       const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness = 1.4f) {
    glm::vec4 ca = vp * glm::vec4(a, 1.0f);
    glm::vec4 cb = vp * glm::vec4(b, 1.0f);
    const float da = ca.z + ca.w;
    const float db = cb.z + cb.w;
    if (da <= 0.0f && db <= 0.0f) return;
    if (da <= 0.0f) ca = glm::mix(ca, cb, da / (da - db));
    else if (db <= 0.0f) cb = glm::mix(cb, ca, db / (db - da));
    if (ca.w <= 0.00001f || cb.w <= 0.00001f) return;
    const glm::vec3 na = glm::vec3(ca) / ca.w;
    const glm::vec3 nb = glm::vec3(cb) / cb.w;
    draw->AddLine({origin.x + (na.x + 1.0f) * 0.5f * size.x, origin.y + (1.0f - na.y) * 0.5f * size.y},
                  {origin.x + (nb.x + 1.0f) * 0.5f * size.x, origin.y + (1.0f - nb.y) * 0.5f * size.y},
                  color, thickness);
}

void DrawWireframeBox3D(ImDrawList* draw, const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                        const glm::mat4& boxToWorld, const glm::vec3& halfExtents,
                        ImU32 color, float thickness = 1.6f) {
    const glm::vec3 h = glm::max(halfExtents, glm::vec3(0.005f));
    glm::vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 local(
            (i & 1) ? h.x : -h.x,
            (i & 2) ? h.y : -h.y,
            (i & 4) ? h.z : -h.z);
        c[i] = glm::vec3(boxToWorld * glm::vec4(local, 1.0f));
    }
    static const int kEdges[12][2] = {
        {0, 1}, {1, 3}, {3, 2}, {2, 0},
        {4, 5}, {5, 7}, {7, 6}, {6, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };
    for (int e = 0; e < 12; ++e) {
        DrawClippedLine3D(draw, vp, origin, size, c[kEdges[e][0]], c[kEdges[e][1]], color, thickness);
    }
}

void DrawWireframeWedge3D(ImDrawList* draw, const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                          const glm::mat4& brushToWorld, const glm::vec3& halfExtents,
                          ImU32 color, float thickness = 2.0f) {
    const glm::vec3 h = glm::max(halfExtents, glm::vec3(0.005f));
    auto xform = [&](float x, float y, float z) {
        return glm::vec3(brushToWorld * glm::vec4(x, y, z, 1.0f));
    };
    // Matches Csg.cpp Wedge: low front at -Z (y = -hy), high back at +Z (y = +hy)
    const glm::vec3 A = xform(-h.x, -h.y, -h.z);
    const glm::vec3 B = xform( h.x, -h.y, -h.z);
    const glm::vec3 C = xform( h.x, -h.y,  h.z);
    const glm::vec3 D = xform(-h.x, -h.y,  h.z);
    const glm::vec3 E = xform(-h.x,  h.y,  h.z);
    const glm::vec3 F = xform( h.x,  h.y,  h.z);

    // Base
    DrawClippedLine3D(draw, vp, origin, size, A, B, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, B, C, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, C, D, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, D, A, color, thickness);
    // Back vertical wall (+Z)
    DrawClippedLine3D(draw, vp, origin, size, D, E, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, C, F, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, E, F, color, thickness);
    // Sloped ramp edges (-Z low -> +Z high)
    DrawClippedLine3D(draw, vp, origin, size, A, E, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, B, F, color, thickness);
    // Center ascent indicator along slope
    const glm::vec3 slopeStart = xform(0.0f, -h.y, -h.z * 0.7f);
    const glm::vec3 slopeEnd = xform(0.0f, h.y, h.z * 0.7f);
    DrawClippedLine3D(draw, vp, origin, size, slopeStart, slopeEnd, color, thickness * 0.75f);
}

void DrawWireframeStairs3D(ImDrawList* draw, const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                           const glm::mat4& brushToWorld, const glm::vec3& halfExtents, int stairSteps,
                           ImU32 color, float thickness = 1.9f) {
    const glm::vec3 h = glm::max(halfExtents, glm::vec3(0.005f));
    const int steps = std::clamp(stairSteps, 2, 64);
    auto xform = [&](float x, float y, float z) {
        return glm::vec3(brushToWorld * glm::vec4(x, y, z, 1.0f));
    };

    // Base & back vertical wall (matches Csg.cpp Stairs: climbs from -Z toward +Z)
    const glm::vec3 A = xform(-h.x, -h.y, -h.z);
    const glm::vec3 B = xform( h.x, -h.y, -h.z);
    const glm::vec3 C = xform( h.x, -h.y,  h.z);
    const glm::vec3 D = xform(-h.x, -h.y,  h.z);
    const glm::vec3 E = xform(-h.x,  h.y,  h.z);
    const glm::vec3 F = xform( h.x,  h.y,  h.z);

    DrawClippedLine3D(draw, vp, origin, size, A, B, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, B, C, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, C, D, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, D, A, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, D, E, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, C, F, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, E, F, color, thickness);

    const float invSteps = 1.0f / static_cast<float>(steps);
    for (int k = 0; k < steps; ++k) {
        const float f0 = static_cast<float>(k) * invSteps;
        const float f1 = static_cast<float>(k + 1) * invSteps;
        const float zFront = -h.z + (2.0f * h.z) * f0;
        const float zBack = -h.z + (2.0f * h.z) * f1;
        const float yPrev = -h.y + (2.0f * h.y) * f0;
        const float yTop = -h.y + (2.0f * h.y) * f1;

        const glm::vec3 rBotL = xform(-h.x, yPrev, zFront);
        const glm::vec3 rBotR = xform( h.x, yPrev, zFront);
        const glm::vec3 rTopL = xform(-h.x, yTop, zFront);
        const glm::vec3 rTopR = xform( h.x, yTop, zFront);
        const glm::vec3 tBackL = xform(-h.x, yTop, zBack);
        const glm::vec3 tBackR = xform( h.x, yTop, zBack);

        // Risers
        DrawClippedLine3D(draw, vp, origin, size, rBotL, rTopL, color, thickness);
        DrawClippedLine3D(draw, vp, origin, size, rBotR, rTopR, color, thickness);
        // Step nosing edge
        DrawClippedLine3D(draw, vp, origin, size, rTopL, rTopR, color, thickness * 0.9f);
        // Tread side edges
        DrawClippedLine3D(draw, vp, origin, size, rTopL, tBackL, color, thickness);
        DrawClippedLine3D(draw, vp, origin, size, rTopR, tBackR, color, thickness);
    }
}

void DrawWireframeQuad3D(ImDrawList* draw, const glm::mat4& vp, const ImVec2& origin, const ImVec2& size,
                         const glm::vec3& center, const glm::vec3& halfU, const glm::vec3& halfV,
                         ImU32 color, float thickness = 2.0f) {
    const glm::vec3 p0 = center - halfU - halfV;
    const glm::vec3 p1 = center + halfU - halfV;
    const glm::vec3 p2 = center + halfU + halfV;
    const glm::vec3 p3 = center - halfU + halfV;
    DrawClippedLine3D(draw, vp, origin, size, p0, p1, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, p1, p2, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, p2, p3, color, thickness);
    DrawClippedLine3D(draw, vp, origin, size, p3, p0, color, thickness);
}

void ComputeMouseRay(const glm::mat4& invVp, const ImVec2& origin, const ImVec2& size,
                     const ImVec2& mousePos, glm::vec3& outOrigin, glm::vec3& outDir) {
    const float nx = ((mousePos.x - origin.x) / std::max(1.0f, size.x)) * 2.0f - 1.0f;
    const float ny = 1.0f - ((mousePos.y - origin.y) / std::max(1.0f, size.y)) * 2.0f;
    glm::vec4 nearP = invVp * glm::vec4(nx, ny, -1.0f, 1.0f);
    glm::vec4 farP = invVp * glm::vec4(nx, ny, 1.0f, 1.0f);
    nearP /= std::abs(nearP.w) > 1e-6f ? nearP.w : 1.0f;
    farP /= std::abs(farP.w) > 1e-6f ? farP.w : 1.0f;
    outOrigin = glm::vec3(nearP);
    const glm::vec3 diff = glm::vec3(farP) - outOrigin;
    const float len = glm::length(diff);
    outDir = (len > 1e-6f) ? (diff / len) : glm::vec3(0.0f, 0.0f, -1.0f);
}

bool IntersectRayPlane(const glm::vec3& rayOrigin, const glm::vec3& rayDir,
                       const glm::vec3& planePoint, const glm::vec3& planeNormal,
                       glm::vec3& outHit) {
    const float denom = glm::dot(rayDir, planeNormal);
    if (std::abs(denom) < 1e-5f) return false;
    const float t = glm::dot(planePoint - rayOrigin, planeNormal) / denom;
    if (t < 0.0f || t > 10000.0f || !std::isfinite(t)) return false;
    outHit = rayOrigin + rayDir * t;
    return true;
}

bool ClosestParamOnAxisFromRay(const glm::vec3& rayOrigin, const glm::vec3& rayDir,
                               const glm::vec3& axisOrigin, const glm::vec3& axisDir,
                               float& outParam) {
    const glm::vec3 w0 = axisOrigin - rayOrigin;
    const float b = glm::dot(axisDir, rayDir);
    const float d = glm::dot(axisDir, w0);
    const float e = glm::dot(rayDir, w0);
    const float denom = 1.0f - b * b;
    if (denom < 1e-5f) return false;
    outParam = (b * e - d) / denom;
    return std::isfinite(outParam);
}

void CancelCsgWall(Editor& editor, ViewportCsgGestureState& csgGesture) {
    if (csgGesture.wallPhase != 0) {
        editor.EndCsgGroupEditLease(csgGesture.groupId);
        csgGesture.wallPhase = 0;
        csgGesture.groupId = 0;
    }
}

void CancelCsgCut(Editor& editor, ViewportCsgGestureState& csgGesture) {
    if (csgGesture.cutPhase != 0) {
        editor.EndCsgGroupEditLease(csgGesture.groupId);
        csgGesture.cutPhase = 0;
        csgGesture.groupId = 0;
        csgGesture.targetBrushId = 0;
        csgGesture.targetFaceIndex = -1;
    }
}

template <typename SelectFn>
void ConfirmCsgWall(Editor& editor, ViewportCsgGestureState& csgGesture,
                    uint32_t localPeerId, SelectFn&& selectSingle) {
    using namespace ZealUI;
    if (csgGesture.wallPhase == 0) return;
    GameObject* grp = editor.scene.Find(csgGesture.groupId);
    if (!grp || !grp->csgGroup) {
        CancelCsgWall(editor, csgGesture);
        return;
    }
    const float minX = std::min(csgGesture.startLocal.x, csgGesture.endLocal.x);
    const float maxX = std::max(csgGesture.startLocal.x, csgGesture.endLocal.x);
    const float minZ = std::min(csgGesture.startLocal.z, csgGesture.endLocal.z);
    const float maxZ = std::max(csgGesture.startLocal.z, csgGesture.endLocal.z);
    const float sizeX = std::max(0.1f, maxX - minX);
    const float sizeZ = std::max(0.1f, maxZ - minZ);
    const float sizeY = std::max(0.1f, csgGesture.height);

    CsgGroupComponent after = csgGesture.beforeGroup;
    CsgBrush brush{};
    brush.brushId = after.AllocateBrushId(localPeerId);
    brush.op = CsgOperation::Add;
    const std::string idxStr = std::to_string(after.operations.size() + 1);
    const CsgToolMode activeTool = editor.csgState.tool;
    const int yawStep = csgGesture.shapeYawStep & 3;
    const bool swappedFootprint = (yawStep % 2) != 0;

    const char* undoLabel = "Add CSG Wall";
    if (activeTool == CsgToolMode::Ramp) {
        brush.name = std::string(TR("Ramp ", "Rampa ")) + idxStr;
        brush.shape = CsgShape::Wedge;
        brush.size = swappedFootprint ? glm::vec3{sizeZ, sizeY, sizeX} : glm::vec3{sizeX, sizeY, sizeZ};
        brush.localTransform.rotation.y = static_cast<float>(yawStep * 90);
        undoLabel = "Add CSG Ramp";
    } else if (activeTool == CsgToolMode::Stairs) {
        brush.name = std::string(TR("Stairs ", "Escalera ")) + idxStr;
        brush.shape = CsgShape::Stairs;
        brush.stairSteps = std::clamp(csgGesture.stairSteps, 2, 64);
        brush.size = swappedFootprint ? glm::vec3{sizeZ, sizeY, sizeX} : glm::vec3{sizeX, sizeY, sizeZ};
        brush.localTransform.rotation.y = static_cast<float>(yawStep * 90);
        undoLabel = "Add CSG Stairs";
    } else {
        brush.name = std::string(TR("Wall ", "Pared ")) + idxStr;
        brush.shape = CsgShape::Box;
        brush.size = {sizeX, sizeY, sizeZ};
    }
    brush.localTransform.position = {
        (minX + maxX) * 0.5f,
        csgGesture.baseY + sizeY * 0.5f,
        (minZ + maxZ) * 0.5f
    };
    after.operations.push_back(brush);
    editor.CommitCsgGroupChange(csgGesture.groupId, csgGesture.beforeGroup, after, undoLabel, true);
    editor.csgState.activeGroupId = csgGesture.groupId;
    editor.csgState.selectedBrushId = brush.brushId;
    editor.csgState.selectedFaceIndex = -1;
    selectSingle(csgGesture.groupId);
    csgGesture.wallPhase = 0;
    csgGesture.groupId = 0;
}

template <typename SelectFn>
void ConfirmCsgCut(Editor& editor, ViewportCsgGestureState& csgGesture,
                   uint32_t localPeerId, SelectFn&& selectSingle) {
    using namespace ZealUI;
    if (csgGesture.cutPhase == 0) return;
    GameObject* grp = editor.scene.Find(csgGesture.groupId);
    if (!grp || !grp->csgGroup) {
        CancelCsgCut(editor, csgGesture);
        return;
    }
    const float uMin = std::min(csgGesture.uStart, csgGesture.uEnd);
    const float uMax = std::max(csgGesture.uStart, csgGesture.uEnd);
    const float vMin = std::min(csgGesture.vStart, csgGesture.vEnd);
    const float vMax = std::max(csgGesture.vStart, csgGesture.vEnd);
    const float uW = std::max(0.1f, uMax - uMin);
    const float vH = std::max(0.1f, vMax - vMin);
    const float uMid = 0.5f * (uMin + uMax);
    const float vMid = 0.5f * (vMin + vMax);

    const glm::vec3 cutCenterOnFace =
        csgGesture.faceCenterLocal + csgGesture.faceULocal * uMid + csgGesture.faceVLocal * vMid;
    glm::mat4 basis(1.0f);
    basis[0] = glm::vec4(csgGesture.faceULocal, 0.0f);
    basis[1] = glm::vec4(csgGesture.faceVLocal, 0.0f);
    basis[2] = glm::vec4(csgGesture.faceNormalLocal, 0.0f);
    basis[3] = glm::vec4(cutCenterOnFace, 1.0f);
    Transform cutTransform = Transform::FromMatrix(basis).value_or(Transform{});
    cutTransform.position = cutCenterOnFace;
    cutTransform.scale = {1.0f, 1.0f, 1.0f};

    CsgGroupComponent after = csgGesture.beforeGroup;
    CsgBrush cut{};
    cut.brushId = after.AllocateBrushId(localPeerId);
    cut.name = std::string(TR("Cut ", "Recorte ")) + std::to_string(after.operations.size() + 1);
    cut.op = CsgOperation::Subtract;
    cut.shape = CsgShape::Box;
    cut.localTransform = cutTransform;
    const float resolvedCutDepth = csgGesture.cutManualDepth
        ? std::max(0.02f, csgGesture.cutDepth)
        : std::max(0.05f, csgGesture.targetWallThickness + 0.04f);
    cut.size = {uW, vH, resolvedCutDepth};
    cut.depthMode = csgGesture.cutManualDepth ? CsgCutDepthMode::Manual : CsgCutDepthMode::Through;
    cut.manualDepth = std::max(0.02f, csgGesture.cutDepth);
    cut.targetBrushId = csgGesture.targetBrushId;
    cut.targetFaceIndex = csgGesture.targetFaceIndex;
    after.operations.push_back(cut);
    editor.CommitCsgGroupChange(csgGesture.groupId, csgGesture.beforeGroup, after, "Add CSG Cut", true);
    editor.csgState.activeGroupId = csgGesture.groupId;
    editor.csgState.selectedBrushId = cut.brushId;
    editor.csgState.selectedFaceIndex = -1;
    selectSingle(csgGesture.groupId);
    csgGesture.cutPhase = 0;
    csgGesture.groupId = 0;
    csgGesture.targetBrushId = 0;
    csgGesture.targetFaceIndex = -1;
}

} // namespace

void Editor::CancelCsgViewportGestures() {
    ViewportCsgGestureState& csgGesture = GetViewportCsgState();
    CancelCsgWall(*this, csgGesture);
    CancelCsgCut(*this, csgGesture);
    if (csgGesture.pieceGizmoUsing) {
        EndCsgGroupEditLease(csgGesture.pieceGizmoGroupId);
        csgGesture.pieceGizmoUsing = false;
        csgGesture.pieceGizmoGroupId = 0;
        csgGesture.pieceGizmoBrushId = 0;
    }
    if (csgGesture.faceDragging) {
        EndCsgGroupEditLease(csgGesture.faceGroupId);
        csgGesture.faceDragging = false;
        csgGesture.faceGroupId = 0;
        csgGesture.faceBrushId = 0;
        csgGesture.faceIndex = -1;
    }
}

void Editor::DrawCsgViewportToolbar(const glm::vec2& vpOrigin, const glm::vec2& vpSize,
                                    bool viewportFocused, bool windowHovered, bool isNavigating, bool& hudHovered) {
    if (playing || !csgState.enabled) return;

    using namespace ZealUI;
    const auto pal = BuildPalette();
    auto& io = ImGui::GetIO();
    ViewportCsgGestureState& csgGesture = GetViewportCsgState();

    // Floating CSG Toolbar inside Viewport when csgState.enabled
    const float csgBarW = std::min(std::max(740.0f, vpSize.x - 124.0f), 840.0f);
    const float csgBarH = 36.0f;
    const ImVec2 csgBarPos{vpOrigin.x + 12.0f, vpOrigin.y + 54.0f};
    ImGui::SetCursorScreenPos(csgBarPos);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, {pal.bgToolbar.x, pal.bgToolbar.y, pal.bgToolbar.z, 0.92f});
    ImGui::PushStyleColor(ImGuiCol_Border, pal.borderStrong);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 5.0f});

    if (ImGui::BeginChild("##ViewportCsgBar", {csgBarW, csgBarH}, ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar)) {
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            hudHovered = true;

        // Active CSG Group selector
        const GameObject* activeGroupObj = scene.Find(csgState.activeGroupId);
        if (!activeGroupObj || !activeGroupObj->csgGroup.has_value()) {
            activeGroupObj = nullptr;
        }
        const bool activeGroupLocked =
            activeGroupObj && IsCsgGroupLockedByOther(activeGroupObj->id);
        std::string previewLabel = activeGroupObj ? activeGroupObj->name : std::string(TR("No Group", "Sin grupo"));
        if (activeGroupLocked) {
            const std::string owner = CsgGroupLockOwnerName(activeGroupObj->id);
            previewLabel = "[Lock] " + previewLabel + (owner.empty() ? "" : (" (" + owner + ")"));
        }

        ImGui::SetNextItemWidth(142.0f);
        if (ImGui::BeginCombo("##CsgGroupSelect", previewLabel.c_str())) {
            hudHovered = true;
            for (const GameObject& cand : scene.objects) {
                if (!cand.csgGroup.has_value()) continue;
                const bool isSel = (cand.id == csgState.activeGroupId);
                const bool locked = IsCsgGroupLockedByOther(cand.id);
                std::string itemLabel = cand.name;
                if (locked) {
                    const std::string owner = CsgGroupLockOwnerName(cand.id);
                    itemLabel += "  [Lock: " + (owner.empty() ? std::string("peer") : owner) + "]";
                }
                ImGui::PushID(static_cast<int>(cand.id));
                if (ImGui::Selectable(itemLabel.c_str(), isSel)) {
                    CancelCsgViewportGestures();
                    csgState.activeGroupId = cand.id;
                    csgState.selectedBrushId = 0;
                    csgState.selectedFaceIndex = -1;
                    SelectSingle(cand.id);
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            if (ImGui::Selectable(TR("+ New Group", "+ Nuevo Grupo"))) {
                CancelCsgViewportGestures();
                const uint32_t newGid = CreateNewCsgGroup();
                if (newGid != 0) {
                    csgState.activeGroupId = newGid;
                    csgState.selectedBrushId = 0;
                    csgState.selectedFaceIndex = -1;
                    SelectSingle(newGid);
                }
            }
            ImGui::EndCombo();
        }

        // Divider
        ImGui::SameLine(0.0f, 6.0f);
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine({sp.x, sp.y + 2.0f}, {sp.x, sp.y + 22.0f},
                                                ImGui::GetColorU32(pal.borderStrong));
            ImGui::Dummy({1.0f, 24.0f});
        }
        ImGui::SameLine(0.0f, 6.0f);

        // Tools: Pared (Wall), Recortar (Cut), Rampa (Ramp), Escalera (Stairs)
        const bool wallActive = (csgState.tool == CsgToolMode::Wall);
        if (RebelUI::Button(TR("Wall##CsgToolWall", "Pared##CsgToolWall"), {58.0f, 24.0f},
                            wallActive ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, wallActive)) {
            CancelCsgViewportGestures();
            csgState.tool = wallActive ? CsgToolMode::None : CsgToolMode::Wall;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Wall tool: drag footprint on ground, then set height",
                                       "Herramienta Pared: arrastra la base en el suelo y luego ajusta la altura"));
        }
        ImGui::SameLine(0.0f, 4.0f);
        const bool cutActive = (csgState.tool == CsgToolMode::Cut);
        if (RebelUI::Button(TR("Cut##CsgToolCut", "Recortar##CsgToolCut"), {70.0f, 24.0f},
                            cutActive ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, cutActive)) {
            CancelCsgViewportGestures();
            csgState.tool = cutActive ? CsgToolMode::None : CsgToolMode::Cut;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Cut tool: drag a doorway or opening directly on any CSG face",
                                       "Herramienta Recortar: arrastra una puerta o hueco sobre cualquier cara CSG"));
        }
        ImGui::SameLine(0.0f, 4.0f);
        const bool rampActive = (csgState.tool == CsgToolMode::Ramp);
        if (RebelUI::Button(TR("Ramp##CsgToolRamp", "Rampa##CsgToolRamp"), {58.0f, 24.0f},
                            rampActive ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, rampActive)) {
            CancelCsgViewportGestures();
            csgState.tool = rampActive ? CsgToolMode::None : CsgToolMode::Ramp;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Ramp tool: drag footprint, set height, press Q to rotate ascent direction",
                                       "Herramienta Rampa: arrastra la base, ajusta la altura y pulsa Q para rotar la subida"));
        }
        ImGui::SameLine(0.0f, 4.0f);
        const bool stairsActive = (csgState.tool == CsgToolMode::Stairs);
        if (RebelUI::Button(TR("Stairs##CsgToolStairs", "Escalera##CsgToolStairs"), {68.0f, 24.0f},
                            stairsActive ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, stairsActive)) {
            CancelCsgViewportGestures();
            csgState.tool = stairsActive ? CsgToolMode::None : CsgToolMode::Stairs;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Stairs tool: drag footprint, set height & step count, press Q to rotate",
                                       "Herramienta Escalera: arrastra la base, ajusta altura y escalones, pulsa Q para rotar"));
        }
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::Checkbox("Auto##CsgAutoRebuildBar", &csgState.autoRebuild);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Auto-rebuild CSG mesh while editing",
                                       "Reconstruir malla CSG automáticamente al editar"));
        }

        // Divider
        ImGui::SameLine(0.0f, 6.0f);
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine({sp.x, sp.y + 2.0f}, {sp.x, sp.y + 22.0f},
                                                ImGui::GetColorU32(pal.borderStrong));
            ImGui::Dummy({1.0f, 24.0f});
        }
        ImGui::SameLine(0.0f, 6.0f);

        // Hybrid Selection Modes: 1 Pieza / 2 Cara / 3 Grupo
        const bool isPiece = (csgState.selectionMode == CsgSelectionMode::Piece && csgState.tool == CsgToolMode::None);
        const bool isFace = (csgState.selectionMode == CsgSelectionMode::Face && csgState.tool == CsgToolMode::None);
        const bool isGroup = (csgState.selectionMode == CsgSelectionMode::Group && csgState.tool == CsgToolMode::None);
        if (RebelUI::Button(TR("1 Piece", "1 Pieza"), {64.0f, 24.0f},
                            isPiece ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, isPiece)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Piece;
            csgState.selectedFaceIndex = -1;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("1 Piece: select and move/edit individual walls or cutouts (doors)",
                                       "1 Pieza: selecciona y mueve/edita una pared o recorte individual (puerta)"));
        }
        ImGui::SameLine(0.0f, 3.0f);
        if (RebelUI::Button(TR("2 Face", "2 Cara"), {58.0f, 24.0f},
                            isFace ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, isFace)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Face;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("2 Face: click any face and drag its 3D handle to push/pull thickness",
                                       "2 Cara: haz clic en una cara y arrastra el tirador 3D para empujar/estirar"));
        }
        ImGui::SameLine(0.0f, 3.0f);
        if (RebelUI::Button(TR("3 Group", "3 Grupo"), {66.0f, 24.0f},
                            isGroup ? RebelUI::Kind::Primary : RebelUI::Kind::Utility, isGroup)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Group;
            csgState.selectedBrushId = 0;
            csgState.selectedFaceIndex = -1;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("3 Group: move/rotate the entire CSG group together",
                                       "3 Grupo: mueve/rota todo el grupo CSG junto"));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    // Inline floating Confirm/Cancel + Quick Numeric Inputs when a Wall/Ramp/Stairs or Cut gesture is active
    if (csgGesture.wallPhase == 2 || csgGesture.cutPhase == 2) {
        const bool isRamp = (csgState.tool == CsgToolMode::Ramp);
        const bool isStairs = (csgState.tool == CsgToolMode::Stairs);
        const bool isDirectional = isRamp || isStairs;
        float gBarW = csgGesture.cutManualDepth ? 635.0f : 530.0f;
        if (csgGesture.wallPhase == 2) {
            if (isStairs) gBarW = 810.0f;
            else if (isRamp) gBarW = 668.0f;
            else gBarW = 548.0f;
        }
        const float gBarH = 34.0f;
        const ImVec2 gBarPos{vpOrigin.x + 12.0f, vpOrigin.y + 96.0f};
        ImGui::SetCursorScreenPos(gBarPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, {pal.bgToolbar.x, pal.bgToolbar.y, pal.bgToolbar.z, 0.94f});
        ImGui::PushStyleColor(ImGuiCol_Border, pal.accentBorder);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 4.0f});
        if (ImGui::BeginChild("##ViewportCsgGestureBar", {gBarW, gBarH}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar)) {
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
                hudHovered = true;
            if (csgGesture.wallPhase == 2) {
                float wX = std::max(0.1f, std::abs(csgGesture.endLocal.x - csgGesture.startLocal.x));
                float dZ = std::max(0.1f, std::abs(csgGesture.endLocal.z - csgGesture.startLocal.z));
                float hY = std::max(0.1f, csgGesture.height);
                const float signX = (csgGesture.endLocal.x >= csgGesture.startLocal.x) ? 1.0f : -1.0f;
                const float signZ = (csgGesture.endLocal.z >= csgGesture.startLocal.z) ? 1.0f : -1.0f;
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(TR("W:", "Ancho:"));
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(54.0f);
                if (ImGui::DragFloat("##WallW", &wX, 0.05f, 0.1f, 200.0f, "%.2f")) {
                    csgGesture.endLocal.x = csgGesture.startLocal.x + signX * std::max(0.1f, wX);
                }
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextUnformatted(isDirectional ? TR("D:", "Fondo:") : TR("D:", "Grosor:"));
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(54.0f);
                if (ImGui::DragFloat("##WallD", &dZ, 0.05f, 0.1f, 200.0f, "%.2f")) {
                    csgGesture.endLocal.z = csgGesture.startLocal.z + signZ * std::max(0.1f, dZ);
                }
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextUnformatted(TR("H:", "Alto:"));
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(54.0f);
                if (ImGui::DragFloat("##WallH", &hY, 0.05f, 0.1f, 200.0f, "%.2f")) {
                    csgGesture.height = std::max(0.1f, hY);
                }
                if (isDirectional) {
                    ImGui::SameLine(0.0f, 6.0f);
                    if (RebelUI::Button(TR("Rotate 90\xC2\xB0 (Q)", "Rotar 90\xC2\xB0 (Q)"), {104.0f, 24.0f},
                                        RebelUI::Kind::Secondary)) {
                        csgGesture.shapeYawStep = (csgGesture.shapeYawStep + 1) % 4;
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", TR("Cycle ascent direction (0\xC2\xB0 / 90\xC2\xB0 / 180\xC2\xB0 / 270\xC2\xB0)",
                                                   "Rotar direcci\xC3\xB3n de subida (0\xC2\xB0 / 90\xC2\xB0 / 180\xC2\xB0 / 270\xC2\xB0)"));
                    }
                }
                if (isStairs) {
                    ImGui::SameLine(0.0f, 6.0f);
                    ImGui::TextUnformatted(TR("Steps:", "Escalones:"));
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::SetNextItemWidth(48.0f);
                    if (ImGui::DragInt("##StairSteps", &csgGesture.stairSteps, 0.25f, 2, 64)) {
                        csgGesture.stairSteps = std::clamp(csgGesture.stairSteps, 2, 64);
                    }
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (RebelUI::Button(TR("Confirm (Enter)", "Confirmar (Intro)"), {116.0f, 24.0f},
                                    RebelUI::Kind::Primary)) {
                    ConfirmCsgWall(*this, csgGesture, CollabLocalPeerId(),
                                   [this](uint32_t id) { SelectSingle(id); });
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (RebelUI::Button(TR("Cancel (Esc)", "Cancelar (Esc)"), {94.0f, 24.0f},
                                    RebelUI::Kind::Utility)) {
                    CancelCsgWall(*this, csgGesture);
                }
            } else if (csgGesture.cutPhase == 2) {
                float cW = std::max(0.1f, std::abs(csgGesture.uEnd - csgGesture.uStart));
                float cH = std::max(0.1f, std::abs(csgGesture.vEnd - csgGesture.vStart));
                const float signU = (csgGesture.uEnd >= csgGesture.uStart) ? 1.0f : -1.0f;
                const float signV = (csgGesture.vEnd >= csgGesture.vStart) ? 1.0f : -1.0f;
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(TR("W:", "Ancho:"));
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(58.0f);
                if (ImGui::DragFloat("##CutW", &cW, 0.05f, 0.1f, 100.0f, "%.2f")) {
                    csgGesture.uEnd = csgGesture.uStart + signU * std::max(0.1f, cW);
                }
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextUnformatted(TR("H:", "Alto:"));
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(58.0f);
                if (ImGui::DragFloat("##CutH", &cH, 0.05f, 0.1f, 100.0f, "%.2f")) {
                    csgGesture.vEnd = csgGesture.vStart + signV * std::max(0.1f, cH);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(csgGesture.cutManualDepth ? TR("Manual Z", "Manual Z")
                                                              : TR("Through", "Atravesar"),
                                    {76.0f, 24.0f},
                                    csgGesture.cutManualDepth ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility,
                                    csgGesture.cutManualDepth)) {
                    csgGesture.cutManualDepth = !csgGesture.cutManualDepth;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Toggle full-wall Through cut vs Manual Z depth",
                                               "Alternar corte Atravesar pared completa o profundidad Z Manual"));
                }
                if (csgGesture.cutManualDepth) {
                    ImGui::SameLine(0.0f, 6.0f);
                    ImGui::TextUnformatted(TR("Z:", "Prof:"));
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::SetNextItemWidth(58.0f);
                    ImGui::DragFloat("##CutD", &csgGesture.cutDepth, 0.02f, 0.02f, 100.0f, "%.2f");
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (RebelUI::Button(TR("Confirm (Enter)", "Confirmar (Intro)"), {116.0f, 24.0f},
                                    RebelUI::Kind::Primary)) {
                    ConfirmCsgCut(*this, csgGesture, CollabLocalPeerId(),
                                  [this](uint32_t id) { SelectSingle(id); });
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (RebelUI::Button(TR("Cancel (Esc)", "Cancelar (Esc)"), {94.0f, 24.0f},
                                    RebelUI::Kind::Utility)) {
                    CancelCsgCut(*this, csgGesture);
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    } else if (!csgState.leaseDeniedNotice.empty()) {
        auto* dl = ImGui::GetWindowDrawList();
        const ImVec2 nSz = ImGui::CalcTextSize(csgState.leaseDeniedNotice.c_str());
        const ImVec2 nMin{vpOrigin.x + 12.0f, vpOrigin.y + 96.0f};
        const ImVec2 nMax{nMin.x + nSz.x + 16.0f, nMin.y + 24.0f};
        dl->AddRectFilled(nMin, nMax, IM_COL32(56, 32, 18, 230), 5.0f);
        dl->AddRect(nMin, nMax, IM_COL32(246, 174, 68, 230), 5.0f, 0, 1.1f);
        dl->AddText({nMin.x + 8.0f, nMin.y + 4.0f}, IM_COL32(255, 224, 170, 255),
                    csgState.leaseDeniedNotice.c_str());
    }

    // Shortcuts 1 / 2 / 3 for Hybrid Selection Modes
    const bool anyPopup =
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if ((viewportFocused || windowHovered) && !io.WantTextInput && !isNavigating &&
        !ImGui::IsMouseDown(1) && !commandPaletteOpen && !anyPopup) {
        if (ImGui::IsKeyPressed(ImGuiKey_1, false)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Piece;
            csgState.selectedFaceIndex = -1;
        } else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Face;
        } else if (ImGui::IsKeyPressed(ImGuiKey_3, false)) {
            CancelCsgViewportGestures();
            csgState.tool = CsgToolMode::None;
            csgState.selectionMode = CsgSelectionMode::Group;
            csgState.selectedBrushId = 0;
            csgState.selectedFaceIndex = -1;
        }
    }
}

bool Editor::DrawCsgPieceGizmo(GameObject* object, const glm::vec2& vpOrigin, const glm::vec2& vpSize,
                               bool selectedIsUI, bool isNavigating, bool dollyEditingWaypoint, bool colliderDragging) {
    ViewportCsgGestureState& csgGesture = GetViewportCsgState();
    const bool csgPieceGizmoActive =
        !playing && csgState.enabled && csgState.tool == CsgToolMode::None &&
        csgState.selectionMode == CsgSelectionMode::Piece &&
        object && object->csgGroup.has_value() && csgState.selectedBrushId != 0 &&
        object->csgGroup->FindBrush(csgState.selectedBrushId) != nullptr &&
        !IsCsgGroupLockedByOther(object->id);

    // Individual CSG Brush Gizmo in "1 Piece" mode (slide doors/walls/pillars directly in 3D!)
    if (csgPieceGizmoActive && !selectedIsUI && !isNavigating && !dollyEditingWaypoint && !colliderDragging) {
        CsgBrush* selBrush = object->csgGroup->FindBrush(csgState.selectedBrushId);
        const auto view = camera.View(), projection = camera.Projection(vpSize.x / vpSize.y);
        const glm::mat4 grpWorld = scene.WorldMatrix(object->id);
        glm::mat4 brushWorld = grpWorld * selBrush->localTransform.Matrix();
        ImGuizmo::PushID("CsgPieceGizmo");
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::AllowAxisFlip(false);
        ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(vpOrigin.x, vpOrigin.y, vpSize.x, vpSize.y);
        const float amount = operation == ImGuizmo::ROTATE ? 15.f : snapValue;
        const float steps[] = {amount, amount, amount};
        const bool brushChanged = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation,
                                                       local ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
                                                       glm::value_ptr(brushWorld), nullptr, snap ? steps : nullptr);
        const bool brushUsing = ImGuizmo::IsUsing();
        if (brushUsing && !csgGesture.pieceGizmoUsing) {
            if (BeginCsgGroupEditLease(object->id)) {
                csgGesture.pieceGizmoUsing = true;
                csgGesture.pieceGizmoGroupId = object->id;
                csgGesture.pieceGizmoBrushId = selBrush->brushId;
                csgGesture.pieceGizmoBeforeGroup = *object->csgGroup;
            }
        }
        if (brushChanged && csgGesture.pieceGizmoUsing) {
            const glm::mat4 nextLocalMat = glm::inverse(grpWorld) * brushWorld;
            if (const std::optional<Transform> nextLocal = Transform::FromMatrix(nextLocalMat)) {
                selBrush->localTransform.position = nextLocal->position;
                selBrush->localTransform.rotation = nextLocal->rotation;
                if (operation == ImGuizmo::SCALE) {
                    const glm::vec3 ratio = glm::max(glm::abs(nextLocal->scale), glm::vec3(0.05f));
                    selBrush->size = glm::max(selBrush->size * ratio, glm::vec3(0.02f));
                    selBrush->localTransform.scale = glm::vec3(1.0f);
                }
                if (csgState.autoRebuild) {
                    RebuildCsgGroup(object->id);
                }
            }
        }
        if (!brushUsing && csgGesture.pieceGizmoUsing) {
            if (GameObject* g = scene.Find(csgGesture.pieceGizmoGroupId); g && g->csgGroup) {
                if (*g->csgGroup != csgGesture.pieceGizmoBeforeGroup) {
                    CommitCsgGroupChange(g->id, csgGesture.pieceGizmoBeforeGroup, *g->csgGroup,
                                         "Transform CSG Brush", true);
                } else {
                    EndCsgGroupEditLease(g->id);
                }
            }
            csgGesture.pieceGizmoUsing = false;
            csgGesture.pieceGizmoGroupId = 0;
            csgGesture.pieceGizmoBrushId = 0;
        }
        ImGuizmo::PopID();
    } else if (csgGesture.pieceGizmoUsing) {
        EndCsgGroupEditLease(csgGesture.pieceGizmoGroupId);
        csgGesture.pieceGizmoUsing = false;
        csgGesture.pieceGizmoGroupId = 0;
        csgGesture.pieceGizmoBrushId = 0;
    }

    return csgPieceGizmoActive;
}

bool Editor::ShouldSuppressMainGizmoForCsg(const GameObject* object) const {
    if (!csgState.enabled) return false;
    const ViewportCsgGestureState& csgGesture = GetViewportCsgState();
    const bool csgPieceGizmoActive =
        !playing && csgState.tool == CsgToolMode::None &&
        csgState.selectionMode == CsgSelectionMode::Piece &&
        object && object->csgGroup.has_value() && csgState.selectedBrushId != 0 &&
        object->csgGroup->FindBrush(csgState.selectedBrushId) != nullptr &&
        !IsCsgGroupLockedByOther(object->id);
    return csgPieceGizmoActive || csgState.tool != CsgToolMode::None || csgGesture.wallPhase != 0 ||
           csgGesture.cutPhase != 0 || csgGesture.faceDragging ||
           (object && object->csgGroup.has_value() && csgState.selectionMode == CsgSelectionMode::Face);
}

void Editor::DrawCsgViewportTools(const glm::vec2& vpOrigin, const glm::vec2& vpSize,
                                  bool hovered, bool hudHovered, bool isNavigating, bool& custom3DHandleCaptured) {
    if (playing || !csgState.enabled) return;

    using namespace ZealUI;
    auto& io = ImGui::GetIO();
    ViewportCsgGestureState& csgGesture = GetViewportCsgState();
    const ImVec2 originIm(vpOrigin.x, vpOrigin.y);
    const ImVec2 sizeIm(vpSize.x, vpSize.y);

    const glm::mat4 view = camera.View();
    const glm::mat4 projection = camera.Projection(sizeIm.x / sizeIm.y);
    const glm::mat4 vp = projection * view;
    const glm::mat4 invVp = glm::inverse(vp);
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(originIm, {originIm.x + sizeIm.x, originIm.y + sizeIm.y}, true);

    glm::vec3 rayO{}, rayD{};
    ComputeMouseRay(invVp, originIm, sizeIm, io.MousePos, rayO, rayD);

    auto raycastCsgUnderMouse = [&](uint32_t& outGroupId, CsgTriangleOrigin& outOrigin,
                                    glm::vec3& outWorldPt, glm::vec3& outWorldNormal) -> bool {
        const int px = static_cast<int>((io.MousePos.x - originIm.x) / sizeIm.x * renderer.Width());
        const int py = renderer.Height() - 1 -
                       static_cast<int>((io.MousePos.y - originIm.y) / sizeIm.y * renderer.Height());
        const uint32_t pickedId = renderer.Pick(px, py);
        auto tryGroup = [&](uint32_t gid) -> bool {
            const GameObject* gObj = scene.Find(gid);
            if (!gObj || !gObj->csgGroup.has_value() || !scene.IsVisible(gid)) return false;
            const CsgBuildResult* build = GetCsgBuild(gid);
            if (!build) return false;
            float hitT = 0.0f;
            if (RaycastCsgBuild(*build, scene.WorldMatrix(gid), rayO, rayD, hitT,
                                outOrigin, outWorldNormal, outWorldPt)) {
                outGroupId = gid;
                return true;
            }
            return false;
        };
        if (pickedId != 0 && tryGroup(pickedId)) return true;
        if (csgState.activeGroupId != 0 && csgState.activeGroupId != pickedId &&
            tryGroup(csgState.activeGroupId)) {
            return true;
        }
        return false;
    };

    // 5a-hover. Live Face Hover Highlight in "2 Face" mode so faces light up under the cursor
    if (csgState.tool == CsgToolMode::None && csgState.selectionMode == CsgSelectionMode::Face &&
        !csgGesture.faceDragging && hovered && !isNavigating && !io.KeyAlt) {
        uint32_t hovGrpId = 0;
        CsgTriangleOrigin hovOrigin{};
        glm::vec3 hovPt{}, hovNorm{};
        if (raycastCsgUnderMouse(hovGrpId, hovOrigin, hovPt, hovNorm)) {
            if (const GameObject* hGrp = scene.Find(hovGrpId); hGrp && hGrp->csgGroup.has_value()) {
                if (const CsgBrush* hBrush = hGrp->csgGroup->FindBrush(hovOrigin.brushId)) {
                    glm::vec3 fcL{}, fnL{}, fuL{}, fvL{};
                    float fW = 0.0f, fH = 0.0f, fThick = 0.0f;
                    if (ComputeCsgBrushFaceFrame(*hBrush, hovOrigin.faceIndex,
                                                 fcL, fnL, fuL, fvL, fW, fH, fThick)) {
                        const glm::mat4 gw = scene.WorldMatrix(hovGrpId);
                        const glm::vec3 fcW = glm::vec3(gw * glm::vec4(fcL, 1.0f));
                        const glm::vec3 huW = glm::vec3(gw * glm::vec4(fuL * (fW * 0.5f), 0.0f));
                        const glm::vec3 hvW = glm::vec3(gw * glm::vec4(fvL * (fH * 0.5f), 0.0f));
                        DrawWireframeQuad3D(draw, vp, originIm, sizeIm, fcW, huW, hvW,
                                            IM_COL32(255, 224, 110, 185), 1.8f);
                    }
                }
            }
        }
    }

    // 5a. Selected CSG Brush Wireframe Highlight (always shows carved Subtract brushes clearly!)
    if (csgState.activeGroupId != 0 && csgState.selectedBrushId != 0) {
        if (GameObject* grp = scene.Find(csgState.activeGroupId);
            grp && grp->csgGroup.has_value() && scene.IsVisible(grp->id)) {
            if (CsgBrush* selBrush = grp->csgGroup->FindBrush(csgState.selectedBrushId)) {
                const glm::mat4 grpWorld = scene.WorldMatrix(grp->id);
                const glm::mat4 brushWorld = grpWorld * selBrush->localTransform.Matrix();
                const ImU32 wireCol = (selBrush->op == CsgOperation::Subtract)
                                          ? IM_COL32(255, 118, 96, 235)
                                          : (selBrush->op == CsgOperation::Intersect)
                                                ? IM_COL32(186, 134, 255, 235)
                                                : IM_COL32(82, 226, 255, 220);
                DrawWireframeBox3D(draw, vp, originIm, sizeIm, brushWorld,
                                   selBrush->size * 0.5f, wireCol, 1.8f);

                // 5b. Interactive 3D Face Push/Pull Handle when in Face mode
                if (csgState.tool == CsgToolMode::None &&
                    csgState.selectionMode == CsgSelectionMode::Face &&
                    csgState.selectedFaceIndex >= 0 && csgState.selectedFaceIndex <= 5) {
                    glm::vec3 fcLocal{}, fnLocal{}, fuLocal{}, fvLocal{};
                    float fW = 0.0f, fH = 0.0f, fThick = 0.0f;
                    if (ComputeCsgBrushFaceFrame(*selBrush, csgState.selectedFaceIndex,
                                                 fcLocal, fnLocal, fuLocal, fvLocal, fW, fH, fThick)) {
                        const glm::vec3 fcWorld = glm::vec3(grpWorld * glm::vec4(fcLocal, 1.0f));
                        const glm::vec3 fnWorldRaw = glm::vec3(grpWorld * glm::vec4(fnLocal, 0.0f));
                        const float fnWorldLen = std::max(1e-4f, glm::length(fnWorldRaw));
                        const glm::vec3 fnWorld = fnWorldRaw / fnWorldLen;
                        const glm::vec3 halfUWorld = glm::vec3(grpWorld * glm::vec4(fuLocal * (fW * 0.5f), 0.0f));
                        const glm::vec3 halfVWorld = glm::vec3(grpWorld * glm::vec4(fvLocal * (fH * 0.5f), 0.0f));

                        DrawWireframeQuad3D(draw, vp, originIm, sizeIm, fcWorld,
                                            halfUWorld, halfVWorld, IM_COL32(255, 214, 82, 245), 2.4f);
                        const glm::vec3 handlePosWorld = fcWorld + fnWorld * 0.22f;
                        DrawClippedLine3D(draw, vp, originIm, sizeIm, fcWorld, handlePosWorld,
                                          IM_COL32(255, 214, 82, 245), 2.0f);

                        // Update or finalize active Face Push/Pull drag
                        if (csgGesture.faceDragging) {
                            GameObject* dragGrp = scene.Find(csgGesture.faceGroupId);
                            CsgBrush* dragBrush =
                                (dragGrp && dragGrp->csgGroup) ? dragGrp->csgGroup->FindBrush(csgGesture.faceBrushId)
                                                               : nullptr;
                            if (!dragGrp || !dragBrush || !ImGui::IsMouseDown(0) ||
                                IsCsgGroupLockedByOther(csgGesture.faceGroupId)) {
                                if (dragGrp && dragGrp->csgGroup &&
                                    *dragGrp->csgGroup != csgGesture.faceBeforeGroup) {
                                    CommitCsgGroupChange(dragGrp->id, csgGesture.faceBeforeGroup,
                                                         *dragGrp->csgGroup, "Push/Pull CSG Face", true);
                                } else {
                                    EndCsgGroupEditLease(csgGesture.faceGroupId);
                                }
                                csgGesture.faceDragging = false;
                            } else {
                                custom3DHandleCaptured = true;
                                float curParam = csgGesture.faceStartParam;
                                if (ClosestParamOnAxisFromRay(rayO, rayD, csgGesture.faceAxisOriginWorld,
                                                              csgGesture.faceAxisDirWorld, curParam)) {
                                    const float worldDelta = curParam - csgGesture.faceStartParam;
                                    const float rawLocalDelta = worldDelta / std::max(0.001f, csgGesture.faceAxisScale);
                                    const float snappedDelta = SnapCsgCoord(rawLocalDelta, snap, snapValue);
                                    const int axis = csgGesture.faceLocalAxis;
                                    const float nextSize =
                                        std::max(0.02f, csgGesture.faceStartSize[axis] + snappedDelta);
                                    const float actualDelta = nextSize - csgGesture.faceStartSize[axis];
                                    dragBrush->size[axis] = nextSize;
                                    dragBrush->localTransform.position =
                                        csgGesture.faceStartPos + csgGesture.faceLocalNormal * (0.5f * actualDelta);
                                    if (csgState.autoRebuild) {
                                        RebuildCsgGroup(dragGrp->id);
                                    }
                                    dirty = true;
                                }
                            }
                        }

                        ImVec2 handleSp{};
                        if (ProjectWorldToScreen(vp, originIm, sizeIm, handlePosWorld, handleSp)) {
                            const float dx = io.MousePos.x - handleSp.x;
                            const float dy = io.MousePos.y - handleSp.y;
                            const bool overHandle =
                                !csgGesture.faceDragging && hovered && !isNavigating && !io.KeyAlt &&
                                (dx * dx + dy * dy <= 144.0f);
                            const float rad = (csgGesture.faceDragging || overHandle) ? 7.5f : 6.0f;
                            const ImVec2 pts[4] = {
                                {handleSp.x, handleSp.y - rad}, {handleSp.x + rad, handleSp.y},
                                {handleSp.x, handleSp.y + rad}, {handleSp.x - rad, handleSp.y}
                            };
                            draw->AddQuadFilled(pts[0], pts[1], pts[2], pts[3],
                                                csgGesture.faceDragging ? IM_COL32(255, 255, 255, 255)
                                                                        : IM_COL32(255, 214, 82, 255));
                            draw->AddQuad(pts[0], pts[1], pts[2], pts[3], IM_COL32(16, 20, 28, 255), 1.6f);

                            if (overHandle) {
                                custom3DHandleCaptured = true;
                                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                if (ImGui::IsMouseClicked(0) && !IsCsgGroupLockedByOther(grp->id)) {
                                    float startParam = 0.0f;
                                    if (ClosestParamOnAxisFromRay(rayO, rayD, handlePosWorld, fnWorld, startParam) &&
                                        BeginCsgGroupEditLease(grp->id)) {
                                        csgGesture.faceDragging = true;
                                        csgGesture.faceGroupId = grp->id;
                                        csgGesture.faceBrushId = selBrush->brushId;
                                        csgGesture.faceIndex = csgState.selectedFaceIndex;
                                        csgGesture.faceAxisOriginWorld = handlePosWorld;
                                        csgGesture.faceAxisDirWorld = fnWorld;
                                        csgGesture.faceStartParam = startParam;
                                        csgGesture.faceAxisScale = fnWorldLen;
                                        csgGesture.faceStartSize = selBrush->size;
                                        csgGesture.faceStartPos = selBrush->localTransform.position;
                                        csgGesture.faceLocalNormal = fnLocal;
                                        csgGesture.faceLocalAxis = csgState.selectedFaceIndex / 2;
                                        csgGesture.faceBeforeGroup = *grp->csgGroup;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 5c. Base -> Height Gesture (Wall, Ramp, Stairs)
    if (IsBaseHeightCsgTool(csgState.tool)) {
        custom3DHandleCaptured = true;
        const bool isDirectionalTool = (csgState.tool == CsgToolMode::Ramp || csgState.tool == CsgToolMode::Stairs);
        if (isDirectionalTool && csgGesture.wallPhase != 0 && !io.WantTextInput &&
            ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
            csgGesture.shapeYawStep = (csgGesture.shapeYawStep + 1) % 4;
        }
        if (csgGesture.wallPhase == 0) {
            if (hovered && !isNavigating && !io.KeyAlt && ImGui::IsMouseClicked(0)) {
                const uint32_t gid = EnsureActiveCsgGroup();
                GameObject* grp = scene.Find(gid);
                if (grp && grp->csgGroup.has_value() && BeginCsgGroupEditLease(gid)) {
                    glm::vec3 hitWorld{0.0f};
                    bool gotHit = false;
                    if (const CsgBuildResult* build = GetCsgBuild(gid)) {
                        float hitT = 0.0f;
                        CsgTriangleOrigin hitOrigin{};
                        glm::vec3 hitNorm{};
                        if (RaycastCsgBuild(*build, scene.WorldMatrix(gid), rayO, rayD, hitT,
                                            hitOrigin, hitNorm, hitWorld)) {
                            gotHit = true;
                        }
                    }
                    if (!gotHit) {
                        gotHit = IntersectRayPlane(rayO, rayD, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, hitWorld);
                    }
                    if (gotHit) {
                        const glm::mat4 invWorld = glm::inverse(scene.WorldMatrix(gid));
                        glm::vec3 hitLocal = glm::vec3(invWorld * glm::vec4(hitWorld, 1.0f));
                        hitLocal.x = SnapCsgCoord(hitLocal.x, snap, snapValue);
                        hitLocal.z = SnapCsgCoord(hitLocal.z, snap, snapValue);
                        csgGesture.wallPhase = 1;
                        csgGesture.groupId = gid;
                        csgGesture.baseY = hitLocal.y;
                        csgGesture.startLocal = hitLocal;
                        csgGesture.endLocal = hitLocal;
                        csgGesture.height = 3.0f;
                        csgGesture.beforeGroup = *grp->csgGroup;
                    } else {
                        EndCsgGroupEditLease(gid);
                    }
                }
            }
        } else if (csgGesture.wallPhase == 1) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(1)) {
                CancelCsgWall(*this, csgGesture);
            } else if (GameObject* grp = scene.Find(csgGesture.groupId)) {
                const glm::mat4 grpWorld = scene.WorldMatrix(grp->id);
                const glm::mat4 invWorld = glm::inverse(grpWorld);
                const glm::vec3 planePtWorld = glm::vec3(grpWorld * glm::vec4(0.0f, csgGesture.baseY, 0.0f, 1.0f));
                const glm::vec3 planeNWorld =
                    glm::normalize(glm::vec3(grpWorld * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)));
                glm::vec3 hitWorld{};
                if (IntersectRayPlane(rayO, rayD, planePtWorld, planeNWorld, hitWorld)) {
                    glm::vec3 hitLocal = glm::vec3(invWorld * glm::vec4(hitWorld, 1.0f));
                    csgGesture.endLocal.x = SnapCsgCoord(hitLocal.x, snap, snapValue);
                    csgGesture.endLocal.z = SnapCsgCoord(hitLocal.z, snap, snapValue);
                    csgGesture.endLocal.y = csgGesture.baseY;
                }
                if (!ImGui::IsMouseDown(0)) {
                    if (std::abs(csgGesture.endLocal.x - csgGesture.startLocal.x) < 0.1f) {
                        csgGesture.endLocal.x = csgGesture.startLocal.x + 0.3f;
                    }
                    if (std::abs(csgGesture.endLocal.z - csgGesture.startLocal.z) < 0.1f) {
                        csgGesture.endLocal.z = csgGesture.startLocal.z + 0.3f;
                    }
                    const glm::vec3 baseCenterLocal(
                        0.5f * (csgGesture.startLocal.x + csgGesture.endLocal.x),
                        csgGesture.baseY,
                        0.5f * (csgGesture.startLocal.z + csgGesture.endLocal.z));
                    csgGesture.heightAxisOriginWorld = glm::vec3(grpWorld * glm::vec4(baseCenterLocal, 1.0f));
                    csgGesture.height = 3.0f;
                    csgGesture.lastHeightMousePos = io.MousePos;
                    float p0 = 0.0f;
                    if (ClosestParamOnAxisFromRay(rayO, rayD, csgGesture.heightAxisOriginWorld,
                                                  {0.0f, 1.0f, 0.0f}, p0)) {
                        csgGesture.heightAnchorParam = p0;
                    } else {
                        csgGesture.heightAnchorParam = 0.0f;
                    }
                    csgGesture.wallPhase = 2;
                }
            } else {
                CancelCsgWall(*this, csgGesture);
            }
        } else if (csgGesture.wallPhase == 2) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(1)) {
                CancelCsgWall(*this, csgGesture);
            } else if ((!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) ||
                       (hovered && !hudHovered && !ImGui::IsAnyItemActive() && ImGui::IsMouseClicked(0))) {
                ConfirmCsgWall(*this, csgGesture, CollabLocalPeerId(),
                               [this](uint32_t id) { SelectSingle(id); });
            } else if (hovered && !hudHovered && !ImGui::IsAnyItemActive()) {
                const float mdx = io.MousePos.x - csgGesture.lastHeightMousePos.x;
                const float mdy = io.MousePos.y - csgGesture.lastHeightMousePos.y;
                if (mdx * mdx + mdy * mdy > 1.0f) {
                    csgGesture.lastHeightMousePos = io.MousePos;
                    float curP = csgGesture.heightAnchorParam;
                    if (ClosestParamOnAxisFromRay(rayO, rayD, csgGesture.heightAxisOriginWorld,
                                                  {0.0f, 1.0f, 0.0f}, curP)) {
                        csgGesture.height = std::max(
                            0.1f, SnapCsgCoord(3.0f + (curP - csgGesture.heightAnchorParam), snap, snapValue));
                    }
                }
            }
        }

        // Draw live Wall / Ramp / Stairs wireframe preview & dimension label
        if (csgGesture.wallPhase == 1 || csgGesture.wallPhase == 2) {
            if (const GameObject* grp = scene.Find(csgGesture.groupId)) {
                const float minX = std::min(csgGesture.startLocal.x, csgGesture.endLocal.x);
                const float maxX = std::max(csgGesture.startLocal.x, csgGesture.endLocal.x);
                const float minZ = std::min(csgGesture.startLocal.z, csgGesture.endLocal.z);
                const float maxZ = std::max(csgGesture.startLocal.z, csgGesture.endLocal.z);
                const float sx = std::max(0.1f, maxX - minX);
                const float sz = std::max(0.1f, maxZ - minZ);
                const float sy = (csgGesture.wallPhase == 1) ? 0.08f : std::max(0.1f, csgGesture.height);
                const glm::vec3 centerLocal((minX + maxX) * 0.5f, csgGesture.baseY + sy * 0.5f, (minZ + maxZ) * 0.5f);
                const int yawStep = csgGesture.shapeYawStep & 3;
                const bool swappedFootprint = (yawStep % 2) != 0;

                Transform previewLocal{};
                previewLocal.position = centerLocal;
                glm::vec3 localHalf{sx * 0.5f, sy * 0.5f, sz * 0.5f};
                if (isDirectionalTool) {
                    previewLocal.rotation.y = static_cast<float>(yawStep * 90);
                    if (swappedFootprint) {
                        localHalf = {sz * 0.5f, sy * 0.5f, sx * 0.5f};
                    }
                }
                const glm::mat4 previewWorld = scene.WorldMatrix(grp->id) * previewLocal.Matrix();
                const ImU32 previewCol = (csgState.tool == CsgToolMode::Ramp)
                                             ? IM_COL32(255, 206, 86, 245)
                                             : (csgState.tool == CsgToolMode::Stairs)
                                                   ? IM_COL32(128, 212, 255, 245)
                                                   : IM_COL32(72, 238, 178, 245);

                if (csgState.tool == CsgToolMode::Ramp) {
                    DrawWireframeWedge3D(draw, vp, originIm, sizeIm, previewWorld, localHalf, previewCol, 2.2f);
                } else if (csgState.tool == CsgToolMode::Stairs) {
                    DrawWireframeStairs3D(draw, vp, originIm, sizeIm, previewWorld, localHalf,
                                          csgGesture.stairSteps, previewCol, 2.0f);
                } else {
                    DrawWireframeBox3D(draw, vp, originIm, sizeIm, previewWorld, localHalf, previewCol, 2.2f);
                }

                ImVec2 labelSp{};
                const glm::vec3 topWorld =
                    glm::vec3(scene.WorldMatrix(grp->id) *
                              glm::vec4(centerLocal.x, csgGesture.baseY + sy + 0.15f, centerLocal.z, 1.0f));
                if (ProjectWorldToScreen(vp, originIm, sizeIm, topWorld, labelSp)) {
                    char dimBuf[96];
                    if (csgState.tool == CsgToolMode::Stairs) {
                        std::snprintf(dimBuf, sizeof(dimBuf), "%.2fm \xC3\x97 %.2fm \xC3\x97 %.2fm (%d %s)",
                                      sx, sy, sz, std::clamp(csgGesture.stairSteps, 2, 64),
                                      TR("steps", "escalones"));
                    } else {
                        std::snprintf(dimBuf, sizeof(dimBuf), "%.2fm \xC3\x97 %.2fm \xC3\x97 %.2fm", sx, sy, sz);
                    }
                    const ImVec2 tSz = ImGui::CalcTextSize(dimBuf);
                    const ImVec2 bMin{labelSp.x - tSz.x * 0.5f - 6.0f, labelSp.y - tSz.y - 6.0f};
                    const ImVec2 bMax{labelSp.x + tSz.x * 0.5f + 6.0f, labelSp.y};
                    draw->AddRectFilled(bMin, bMax, IM_COL32(16, 22, 30, 230), 4.0f);
                    draw->AddRect(bMin, bMax, previewCol, 4.0f, 0, 1.0f);
                    draw->AddText({bMin.x + 6.0f, bMin.y + 3.0f}, IM_COL32(236, 248, 244, 255), dimBuf);
                }
            }
        }
    }

    // 5d. Cut Gesture (Rectangle on Target Wall Face)
    if (csgState.tool == CsgToolMode::Cut) {
        custom3DHandleCaptured = true;
        if (csgGesture.cutPhase == 0) {
            if (hovered && !isNavigating && !io.KeyAlt) {
                uint32_t hitGroupId = 0;
                CsgTriangleOrigin hitOrigin{};
                glm::vec3 hitWorldPt{}, hitWorldNorm{};
                if (raycastCsgUnderMouse(hitGroupId, hitOrigin, hitWorldPt, hitWorldNorm)) {
                    if (GameObject* grp = scene.Find(hitGroupId); grp && grp->csgGroup.has_value()) {
                        if (const CsgBrush* targetBrush = grp->csgGroup->FindBrush(hitOrigin.brushId)) {
                            glm::vec3 fcL{}, fnL{}, fuL{}, fvL{};
                            float fW = 0.0f, fH = 0.0f, fThick = 0.3f;
                            if (ComputeCsgBrushFaceFrame(*targetBrush, hitOrigin.faceIndex,
                                                         fcL, fnL, fuL, fvL, fW, fH, fThick)) {
                                const glm::mat4 grpWorld = scene.WorldMatrix(hitGroupId);
                                const glm::vec3 fcW = glm::vec3(grpWorld * glm::vec4(fcL, 1.0f));
                                const glm::vec3 huW = glm::vec3(grpWorld * glm::vec4(fuL * (fW * 0.5f), 0.0f));
                                const glm::vec3 hvW = glm::vec3(grpWorld * glm::vec4(fvL * (fH * 0.5f), 0.0f));
                                DrawWireframeQuad3D(draw, vp, originIm, sizeIm, fcW, huW, hvW,
                                                    IM_COL32(255, 118, 96, 235), 2.2f);

                                if (ImGui::IsMouseClicked(0) && BeginCsgGroupEditLease(hitGroupId)) {
                                    const glm::mat4 invWorld = glm::inverse(grpWorld);
                                    const glm::vec3 hitLocal = glm::vec3(invWorld * glm::vec4(hitWorldPt, 1.0f));
                                    const glm::vec3 rel = hitLocal - fcL;
                                    const float u0 = SnapCsgCoord(glm::dot(rel, fuL), snap, snapValue);
                                    const float v0 = SnapCsgCoord(glm::dot(rel, fvL), snap, snapValue);
                                    csgGesture.cutPhase = 1;
                                    csgGesture.groupId = hitGroupId;
                                    csgGesture.targetBrushId = hitOrigin.brushId;
                                    csgGesture.targetFaceIndex = hitOrigin.faceIndex;
                                    csgGesture.faceCenterLocal = fcL;
                                    csgGesture.faceNormalLocal = fnL;
                                    csgGesture.faceULocal = fuL;
                                    csgGesture.faceVLocal = fvL;
                                    csgGesture.targetWallThickness = fThick;
                                    csgGesture.cutDepth = std::max(0.05f, std::min(0.15f, fThick * 0.5f));
                                    csgGesture.uStart = u0;
                                    csgGesture.vStart = v0;
                                    csgGesture.uEnd = u0;
                                    csgGesture.vEnd = v0;
                                    csgGesture.beforeGroup = *grp->csgGroup;
                                }
                            }
                        }
                    }
                }
            }
        } else if (csgGesture.cutPhase == 1) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(1)) {
                CancelCsgCut(*this, csgGesture);
            } else if (GameObject* grp = scene.Find(csgGesture.groupId)) {
                const glm::mat4 grpWorld = scene.WorldMatrix(grp->id);
                const glm::mat4 invWorld = glm::inverse(grpWorld);
                const glm::vec3 fcWorld = glm::vec3(grpWorld * glm::vec4(csgGesture.faceCenterLocal, 1.0f));
                const glm::vec3 fnWorld =
                    glm::normalize(glm::vec3(grpWorld * glm::vec4(csgGesture.faceNormalLocal, 0.0f)));
                glm::vec3 hitWorld{};
                if (IntersectRayPlane(rayO, rayD, fcWorld, fnWorld, hitWorld)) {
                    const glm::vec3 hitLocal = glm::vec3(invWorld * glm::vec4(hitWorld, 1.0f));
                    const glm::vec3 rel = hitLocal - csgGesture.faceCenterLocal;
                    csgGesture.uEnd = SnapCsgCoord(glm::dot(rel, csgGesture.faceULocal), snap, snapValue);
                    csgGesture.vEnd = SnapCsgCoord(glm::dot(rel, csgGesture.faceVLocal), snap, snapValue);
                }
                if (!ImGui::IsMouseDown(0)) {
                    if (std::abs(csgGesture.uEnd - csgGesture.uStart) < 0.08f &&
                        std::abs(csgGesture.vEnd - csgGesture.vStart) < 0.08f) {
                        csgGesture.uStart -= 0.5f;
                        csgGesture.uEnd += 0.5f;
                        csgGesture.vStart -= 1.05f;
                        csgGesture.vEnd += 1.05f;
                    }
                    csgGesture.cutPhase = 2;
                }
            } else {
                CancelCsgCut(*this, csgGesture);
            }
        } else if (csgGesture.cutPhase == 2) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(1)) {
                CancelCsgCut(*this, csgGesture);
            } else if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
                ConfirmCsgCut(*this, csgGesture, CollabLocalPeerId(),
                              [this](uint32_t id) { SelectSingle(id); });
            }
        }

        // Draw live Cut wireframe preview & dimension label
        if (csgGesture.cutPhase == 1 || csgGesture.cutPhase == 2) {
            if (const GameObject* grp = scene.Find(csgGesture.groupId)) {
                const float uMin = std::min(csgGesture.uStart, csgGesture.uEnd);
                const float uMax = std::max(csgGesture.uStart, csgGesture.uEnd);
                const float vMin = std::min(csgGesture.vStart, csgGesture.vEnd);
                const float vMax = std::max(csgGesture.vStart, csgGesture.vEnd);
                const float uW = std::max(0.1f, uMax - uMin);
                const float vH = std::max(0.1f, vMax - vMin);
                const float uMid = 0.5f * (uMin + uMax);
                const float vMid = 0.5f * (vMin + vMax);
                const float previewDepth = csgGesture.cutManualDepth
                    ? std::max(0.02f, csgGesture.cutDepth)
                    : std::max(0.05f, csgGesture.targetWallThickness + 0.04f);
                const float inwardHalf = csgGesture.cutManualDepth
                    ? (previewDepth * 0.5f)
                    : (csgGesture.targetWallThickness * 0.5f);
                const glm::vec3 centerLocal =
                    csgGesture.faceCenterLocal + csgGesture.faceULocal * uMid + csgGesture.faceVLocal * vMid -
                    csgGesture.faceNormalLocal * inwardHalf;
                glm::mat4 basis(1.0f);
                basis[0] = glm::vec4(csgGesture.faceULocal, 0.0f);
                basis[1] = glm::vec4(csgGesture.faceVLocal, 0.0f);
                basis[2] = glm::vec4(csgGesture.faceNormalLocal, 0.0f);
                basis[3] = glm::vec4(centerLocal, 1.0f);
                const glm::mat4 previewWorld = scene.WorldMatrix(grp->id) * basis;
                DrawWireframeBox3D(draw, vp, originIm, sizeIm, previewWorld,
                                   {uW * 0.5f, vH * 0.5f, previewDepth * 0.5f}, IM_COL32(255, 92, 82, 245), 2.2f);
                ImVec2 labelSp{};
                const glm::vec3 labelWorld = glm::vec3(
                    scene.WorldMatrix(grp->id) *
                    glm::vec4(csgGesture.faceCenterLocal + csgGesture.faceULocal * uMid +
                                  csgGesture.faceVLocal * (vMax + 0.12f) + csgGesture.faceNormalLocal * 0.06f,
                              1.0f));
                if (ProjectWorldToScreen(vp, originIm, sizeIm, labelWorld, labelSp)) {
                    char dimBuf[96];
                    if (csgGesture.cutManualDepth) {
                        std::snprintf(dimBuf, sizeof(dimBuf), "%.2fm \xC3\x97 %.2fm \xC3\x97 %.2fm", uW, vH, previewDepth);
                    } else {
                        std::snprintf(dimBuf, sizeof(dimBuf), "%.2fm \xC3\x97 %.2fm (%s)", uW, vH,
                                      TR("Through", "Atravesar"));
                    }
                    const ImVec2 tSz = ImGui::CalcTextSize(dimBuf);
                    const ImVec2 bMin{labelSp.x - tSz.x * 0.5f - 6.0f, labelSp.y - tSz.y - 6.0f};
                    const ImVec2 bMax{labelSp.x + tSz.x * 0.5f + 6.0f, labelSp.y};
                    draw->AddRectFilled(bMin, bMax, IM_COL32(28, 16, 18, 232), 4.0f);
                    draw->AddRect(bMin, bMax, IM_COL32(255, 92, 82, 225), 4.0f, 0, 1.0f);
                    draw->AddText({bMin.x + 6.0f, bMin.y + 3.0f}, IM_COL32(255, 232, 228, 255), dimBuf);
                }
            }
        }
    }

    // 5e. Double-click on a CSG surface automatically switches to Face mode & selects that exact (brushId, faceIndex)
    if (csgState.tool == CsgToolMode::None && !custom3DHandleCaptured &&
        hovered && !isNavigating && !io.KeyAlt && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing() &&
        ImGui::IsMouseDoubleClicked(0)) {
        uint32_t hitGroupId = 0;
        CsgTriangleOrigin hitOrigin{};
        glm::vec3 hitWorldPt{}, hitWorldNorm{};
        if (raycastCsgUnderMouse(hitGroupId, hitOrigin, hitWorldPt, hitWorldNorm)) {
            SelectSingle(hitGroupId);
            csgState.activeGroupId = hitGroupId;
            csgState.selectionMode = CsgSelectionMode::Face;
            csgState.selectedBrushId = hitOrigin.brushId;
            csgState.selectedFaceIndex = hitOrigin.faceIndex;
            custom3DHandleCaptured = true;
        }
    }

    draw->PopClipRect();
}

bool Editor::TryPickCsgInViewport(uint32_t picked, const glm::vec2& vpOrigin, const glm::vec2& vpSize) {
    if (picked == 0 || !csgState.enabled) return false;
    const GameObject* pickedObj = scene.Find(picked);
    if (!pickedObj || !pickedObj->csgGroup.has_value()) return false;

    SelectSingle(picked);
    csgState.activeGroupId = picked;
    if (csgState.selectionMode == CsgSelectionMode::Group) {
        csgState.selectedBrushId = 0;
        csgState.selectedFaceIndex = -1;
    } else if (const CsgBuildResult* build = GetCsgBuild(picked)) {
        const ImVec2 originIm(vpOrigin.x, vpOrigin.y);
        const ImVec2 sizeIm(vpSize.x, vpSize.y);
        const glm::mat4 vpPick = camera.Projection(sizeIm.x / sizeIm.y) * camera.View();
        const glm::mat4 invVpPick = glm::inverse(vpPick);
        glm::vec3 rO{}, rD{};
        ComputeMouseRay(invVpPick, originIm, sizeIm, ImGui::GetIO().MousePos, rO, rD);
        float hitT = 0.0f;
        CsgTriangleOrigin hitOrigin{};
        glm::vec3 hitN{}, hitP{};
        if (RaycastCsgBuild(*build, scene.WorldMatrix(picked), rO, rD, hitT,
                            hitOrigin, hitN, hitP)) {
            csgState.selectedBrushId = hitOrigin.brushId;
            csgState.selectedFaceIndex =
                (csgState.selectionMode == CsgSelectionMode::Face) ? hitOrigin.faceIndex : -1;
        } else {
            csgState.selectedBrushId = 0;
            csgState.selectedFaceIndex = -1;
        }
    }
    return true;
}
