#pragma once
#include "EditorPreferences.h"
#include <imgui.h>
#include <glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

// Modern, ergonomic UI toolkit for Zeal Engine.
// Layered obsidian surfaces, dynamic crimson (or user-selected) accent, crisp procedural vector icons.
namespace RebelUI {

enum class Kind { Primary, Secondary, Utility, Destructive, Icon, Toggle, Play };

enum class Icon {
    None = 0,
    Zeal,
    Cube,
    Light,
    Camera,
    Player,
    Empty,
    Eye,
    EyeOff,
    Play,
    Pause,
    Stop,
    Save,
    Undo,
    Redo,
    Plus,
    Duplicate,
    Trash,
    Close,
    More,
    Move,
    Rotate,
    Scale,
    Local,
    World,
    Snap,
    Grid,
    Search,
    Refresh,
    Folder,
    Texture,
    Prefab,
    Scene,
    Script,
    AllAssets,
    Flashlight,
    Characters,
    Settings,
    Transform,
    Collider,
    Mesh
};

struct State {
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool selected = false;
    bool disabled = false;
};

inline void DrawIcon(ImDrawList& draw, Icon icon, ImVec2 center, float size, ImU32 col) {
    if (icon == Icon::None) return;
    const float r = size * 0.5f;
    const float cx = std::floor(center.x) + 0.5f;
    const float cy = std::floor(center.y) + 0.5f;
    const float t = std::max(1.25f, size * 0.105f);

    switch (icon) {
    case Icon::Zeal: {
        // Bold geometric "Z" emblem
        const ImVec2 pts[4] = {
            {cx - r * 0.65f, cy - r * 0.65f},
            {cx + r * 0.65f, cy - r * 0.65f},
            {cx - r * 0.65f, cy + r * 0.65f},
            {cx + r * 0.65f, cy + r * 0.65f}
        };
        draw.AddPolyline(pts, 4, col, 0, t * 1.45f);
        break;
    }
    case Icon::Cube:
    case Icon::Mesh: {
        // Isometric wireframe cube
        const float dx = r * 0.78f, dy = r * 0.42f, h = r * 0.85f;
        const ImVec2 top{cx, cy - h};
        const ImVec2 tl{cx - dx, cy - h + dy};
        const ImVec2 tr{cx + dx, cy - h + dy};
        const ImVec2 mid{cx, cy - h + 2.0f * dy};
        const ImVec2 bl{cx - dx, cy + h - dy};
        const ImVec2 br{cx + dx, cy + h - dy};
        const ImVec2 bot{cx, cy + h};
        const ImVec2 outer[6] = {top, tr, br, bot, bl, tl};
        draw.AddPolyline(outer, 6, col, ImDrawFlags_Closed, t);
        draw.AddLine(tl, mid, col, t);
        draw.AddLine(tr, mid, col, t);
        draw.AddLine(mid, bot, col, t);
        break;
    }
    case Icon::Light: {
        // Crisp sun/light rays
        draw.AddCircle({cx, cy}, r * 0.42f, col, 16, t);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * 0.78539816f;
            const float c = std::cos(a), s = std::sin(a);
            draw.AddLine({cx + c * r * 0.64f, cy + s * r * 0.64f},
                         {cx + c * r * 0.96f, cy + s * r * 0.96f}, col, t);
        }
        break;
    }
    case Icon::Camera: {
        // Video camera body + lens cone
        draw.AddRect({cx - r * 0.85f, cy - r * 0.50f}, {cx + r * 0.25f, cy + r * 0.50f}, col, 1.5f, 0, t);
        const ImVec2 lens[4] = {
            {cx + r * 0.30f, cy - r * 0.22f},
            {cx + r * 0.88f, cy - r * 0.52f},
            {cx + r * 0.88f, cy + r * 0.52f},
            {cx + r * 0.30f, cy + r * 0.22f}
        };
        draw.AddPolyline(lens, 4, col, ImDrawFlags_Closed, t);
        break;
    }
    case Icon::Player:
    case Icon::Characters: {
        // Minimal person silhouette
        draw.AddCircle({cx, cy - r * 0.42f}, r * 0.32f, col, 16, t);
        draw.PathArcTo({cx, cy + r * 0.85f}, r * 0.72f, 3.55f, 5.87f, 12);
        draw.PathStroke(col, 0, t);
        break;
    }
    case Icon::Empty: {
        // Dashed/corner frame
        draw.AddCircle({cx, cy}, r * 0.22f, col, 12, t);
        draw.AddLine({cx - r * 0.75f, cy}, {cx - r * 0.35f, cy}, col, t);
        draw.AddLine({cx + r * 0.35f, cy}, {cx + r * 0.75f, cy}, col, t);
        draw.AddLine({cx, cy - r * 0.75f}, {cx, cy - r * 0.35f}, col, t);
        draw.AddLine({cx, cy + r * 0.35f}, {cx, cy + r * 0.75f}, col, t);
        break;
    }
    case Icon::Eye: {
        // Open eye
        draw.PathArcTo({cx, cy + r * 0.52f}, r * 1.05f, 4.02f, 5.40f, 12);
        draw.PathStroke(col, 0, t);
        draw.PathArcTo({cx, cy - r * 0.52f}, r * 1.05f, 0.88f, 2.26f, 12);
        draw.PathStroke(col, 0, t);
        draw.AddCircleFilled({cx, cy}, r * 0.28f, col, 12);
        break;
    }
    case Icon::EyeOff: {
        // Slashed eye
        draw.PathArcTo({cx, cy + r * 0.52f}, r * 1.05f, 4.02f, 5.40f, 12);
        draw.PathStroke(col, 0, t);
        draw.PathArcTo({cx, cy - r * 0.52f}, r * 1.05f, 0.88f, 2.26f, 12);
        draw.PathStroke(col, 0, t);
        draw.AddLine({cx - r * 0.75f, cy - r * 0.65f}, {cx + r * 0.75f, cy + r * 0.65f}, col, t * 1.15f);
        break;
    }
    case Icon::Play: {
        draw.AddTriangleFilled(
            {cx - r * 0.45f, cy - r * 0.68f},
            {cx + r * 0.72f, cy},
            {cx - r * 0.45f, cy + r * 0.68f}, col);
        break;
    }
    case Icon::Pause: {
        const float bw = std::max(2.0f, r * 0.36f);
        draw.AddRectFilled({cx - r * 0.52f, cy - r * 0.62f}, {cx - r * 0.52f + bw, cy + r * 0.62f}, col, 1.0f);
        draw.AddRectFilled({cx + r * 0.52f - bw, cy - r * 0.62f}, {cx + r * 0.52f, cy + r * 0.62f}, col, 1.0f);
        break;
    }
    case Icon::Stop: {
        draw.AddRectFilled({cx - r * 0.55f, cy - r * 0.55f}, {cx + r * 0.55f, cy + r * 0.55f}, col, 1.5f);
        break;
    }
    case Icon::Save: {
        // Floppy disk
        const ImVec2 outline[5] = {
            {cx - r * 0.75f, cy - r * 0.75f},
            {cx + r * 0.42f, cy - r * 0.75f},
            {cx + r * 0.75f, cy - r * 0.42f},
            {cx + r * 0.75f, cy + r * 0.75f},
            {cx - r * 0.75f, cy + r * 0.75f}
        };
        draw.AddPolyline(outline, 5, col, ImDrawFlags_Closed, t);
        draw.AddRect({cx - r * 0.40f, cy - r * 0.75f}, {cx + r * 0.28f, cy - r * 0.22f}, col, 0.0f, 0, t * 0.9f);
        draw.AddRect({cx - r * 0.45f, cy + r * 0.12f}, {cx + r * 0.45f, cy + r * 0.75f}, col, 0.0f, 0, t * 0.9f);
        break;
    }
    case Icon::Undo: {
        draw.PathArcTo({cx + r * 0.08f, cy + r * 0.22f}, r * 0.55f, 3.65f, 6.10f, 12);
        draw.PathStroke(col, 0, t);
        draw.AddLine({cx - r * 0.65f, cy - r * 0.12f}, {cx - r * 0.18f, cy - r * 0.58f}, col, t);
        draw.AddLine({cx - r * 0.65f, cy - r * 0.12f}, {cx - r * 0.18f, cy + r * 0.18f}, col, t);
        break;
    }
    case Icon::Redo: {
        draw.PathArcTo({cx - r * 0.08f, cy + r * 0.22f}, r * 0.55f, 3.32f, 5.77f, 12);
        draw.PathStroke(col, 0, t);
        draw.AddLine({cx + r * 0.65f, cy - r * 0.12f}, {cx + r * 0.18f, cy - r * 0.58f}, col, t);
        draw.AddLine({cx + r * 0.65f, cy - r * 0.12f}, {cx + r * 0.18f, cy + r * 0.18f}, col, t);
        break;
    }
    case Icon::Plus: {
        draw.AddLine({cx - r * 0.65f, cy}, {cx + r * 0.65f, cy}, col, t * 1.2f);
        draw.AddLine({cx, cy - r * 0.65f}, {cx, cy + r * 0.65f}, col, t * 1.2f);
        break;
    }
    case Icon::Duplicate: {
        draw.AddRect({cx - r * 0.30f, cy - r * 0.30f}, {cx + r * 0.72f, cy + r * 0.72f}, col, 1.5f, 0, t);
        const ImVec2 back[4] = {
            {cx - r * 0.30f, cy + r * 0.35f},
            {cx - r * 0.72f, cy + r * 0.35f},
            {cx - r * 0.72f, cy - r * 0.72f},
            {cx + r * 0.35f, cy - r * 0.72f}
        };
        draw.AddPolyline(back, 4, col, 0, t);
        break;
    }
    case Icon::Trash: {
        draw.AddLine({cx - r * 0.72f, cy - r * 0.48f}, {cx + r * 0.72f, cy - r * 0.48f}, col, t);
        draw.AddRect({cx - r * 0.26f, cy - r * 0.76f}, {cx + r * 0.26f, cy - r * 0.48f}, col, 1.0f, 0, t);
        draw.AddRect({cx - r * 0.52f, cy - r * 0.48f}, {cx + r * 0.52f, cy + r * 0.76f}, col, 1.5f, 0, t);
        draw.AddLine({cx - r * 0.18f, cy - r * 0.18f}, {cx - r * 0.18f, cy + r * 0.46f}, col, t * 0.9f);
        draw.AddLine({cx + r * 0.18f, cy - r * 0.18f}, {cx + r * 0.18f, cy + r * 0.46f}, col, t * 0.9f);
        break;
    }
    case Icon::Close: {
        draw.AddLine({cx - r * 0.55f, cy - r * 0.55f}, {cx + r * 0.55f, cy + r * 0.55f}, col, t * 1.15f);
        draw.AddLine({cx + r * 0.55f, cy - r * 0.55f}, {cx - r * 0.55f, cy + r * 0.55f}, col, t * 1.15f);
        break;
    }
    case Icon::More: {
        const float dr = std::max(1.3f, r * 0.18f);
        draw.AddCircleFilled({cx - r * 0.52f, cy}, dr, col);
        draw.AddCircleFilled({cx, cy}, dr, col);
        draw.AddCircleFilled({cx + r * 0.52f, cy}, dr, col);
        break;
    }
    case Icon::Move: {
        // 4-way arrows
        draw.AddLine({cx - r * 0.80f, cy}, {cx + r * 0.80f, cy}, col, t);
        draw.AddLine({cx, cy - r * 0.80f}, {cx, cy + r * 0.80f}, col, t);
        const float a = r * 0.30f;
        draw.AddTriangleFilled({cx, cy - r * 0.92f}, {cx - a, cy - r * 0.52f}, {cx + a, cy - r * 0.52f}, col);
        draw.AddTriangleFilled({cx, cy + r * 0.92f}, {cx - a, cy + r * 0.52f}, {cx + a, cy + r * 0.52f}, col);
        draw.AddTriangleFilled({cx - r * 0.92f, cy}, {cx - r * 0.52f, cy - a}, {cx - r * 0.52f, cy + a}, col);
        draw.AddTriangleFilled({cx + r * 0.92f, cy}, {cx + r * 0.52f, cy - a}, {cx + r * 0.52f, cy + a}, col);
        break;
    }
    case Icon::Rotate: {
        draw.PathArcTo({cx, cy}, r * 0.68f, 0.55f, 5.45f, 20);
        draw.PathStroke(col, 0, t * 1.1f);
        draw.AddTriangleFilled(
            {cx + r * 0.72f, cy - r * 0.25f},
            {cx + r * 0.28f, cy - r * 0.72f},
            {cx + r * 0.86f, cy - r * 0.74f}, col);
        break;
    }
    case Icon::Scale: {
        draw.AddRect({cx - r * 0.75f, cy - r * 0.25f}, {cx + r * 0.25f, cy + r * 0.75f}, col, 1.0f, 0, t);
        draw.AddLine({cx + r * 0.05f, cy - r * 0.05f}, {cx + r * 0.75f, cy - r * 0.75f}, col, t);
        draw.AddLine({cx + r * 0.30f, cy - r * 0.75f}, {cx + r * 0.75f, cy - r * 0.75f}, col, t);
        draw.AddLine({cx + r * 0.75f, cy - r * 0.30f}, {cx + r * 0.75f, cy - r * 0.75f}, col, t);
        break;
    }
    case Icon::World: {
        draw.AddCircle({cx, cy}, r * 0.74f, col, 20, t);
        draw.AddLine({cx - r * 0.74f, cy}, {cx + r * 0.74f, cy}, col, t * 0.85f);
        draw.AddLine({cx, cy - r * 0.74f}, {cx, cy + r * 0.74f}, col, t * 0.85f);
        draw.PathArcTo({cx + r * 0.52f, cy}, r * 0.90f, 2.55f, 3.73f, 10);
        draw.PathStroke(col, 0, t * 0.85f);
        draw.PathArcTo({cx - r * 0.52f, cy}, r * 0.90f, -0.59f, 0.59f, 10);
        draw.PathStroke(col, 0, t * 0.85f);
        break;
    }
    case Icon::Local: {
        // Local 3-axis triad
        draw.AddLine({cx - r * 0.2f, cy + r * 0.25f}, {cx - r * 0.2f, cy - r * 0.75f}, col, t * 1.1f);
        draw.AddLine({cx - r * 0.2f, cy + r * 0.25f}, {cx + r * 0.75f, cy + r * 0.25f}, col, t * 1.1f);
        draw.AddLine({cx - r * 0.2f, cy + r * 0.25f}, {cx - r * 0.75f, cy + r * 0.75f}, col, t * 1.1f);
        break;
    }
    case Icon::Snap: {
        // U-magnet
        draw.PathArcTo({cx, cy - r * 0.08f}, r * 0.56f, 0.0f, 3.14159f, 14);
        draw.PathStroke(col, 0, t * 1.3f);
        draw.AddLine({cx - r * 0.56f, cy - r * 0.08f}, {cx - r * 0.56f, cy - r * 0.70f}, col, t * 1.3f);
        draw.AddLine({cx + r * 0.56f, cy - r * 0.08f}, {cx + r * 0.56f, cy - r * 0.70f}, col, t * 1.3f);
        break;
    }
    case Icon::Grid: {
        draw.AddRect({cx - r * 0.72f, cy - r * 0.72f}, {cx + r * 0.72f, cy + r * 0.72f}, col, 1.5f, 0, t);
        draw.AddLine({cx - r * 0.24f, cy - r * 0.72f}, {cx - r * 0.24f, cy + r * 0.72f}, col, t * 0.85f);
        draw.AddLine({cx + r * 0.24f, cy - r * 0.72f}, {cx + r * 0.24f, cy + r * 0.72f}, col, t * 0.85f);
        draw.AddLine({cx - r * 0.72f, cy - r * 0.24f}, {cx + r * 0.72f, cy - r * 0.24f}, col, t * 0.85f);
        draw.AddLine({cx - r * 0.72f, cy + r * 0.24f}, {cx + r * 0.72f, cy + r * 0.24f}, col, t * 0.85f);
        break;
    }
    case Icon::Search: {
        draw.AddCircle({cx - r * 0.18f, cy - r * 0.18f}, r * 0.52f, col, 16, t * 1.1f);
        draw.AddLine({cx + r * 0.20f, cy + r * 0.20f}, {cx + r * 0.75f, cy + r * 0.75f}, col, t * 1.35f);
        break;
    }
    case Icon::Refresh: {
        draw.PathArcTo({cx, cy}, r * 0.64f, 0.35f, 5.40f, 18);
        draw.PathStroke(col, 0, t * 1.1f);
        draw.AddTriangleFilled(
            {cx + r * 0.75f, cy - r * 0.15f},
            {cx + r * 0.32f, cy - r * 0.65f},
            {cx + r * 0.85f, cy - r * 0.65f}, col);
        break;
    }
    case Icon::Folder:
    case Icon::AllAssets: {
        const ImVec2 pts[6] = {
            {cx - r * 0.82f, cy - r * 0.62f},
            {cx - r * 0.18f, cy - r * 0.62f},
            {cx + r * 0.02f, cy - r * 0.38f},
            {cx + r * 0.82f, cy - r * 0.38f},
            {cx + r * 0.82f, cy + r * 0.62f},
            {cx - r * 0.82f, cy + r * 0.62f}
        };
        draw.AddPolyline(pts, 6, col, ImDrawFlags_Closed, t);
        break;
    }
    case Icon::Texture: {
        draw.AddRect({cx - r * 0.76f, cy - r * 0.68f}, {cx + r * 0.76f, cy + r * 0.68f}, col, 1.5f, 0, t);
        draw.AddCircleFilled({cx - r * 0.32f, cy - r * 0.22f}, r * 0.16f, col);
        const ImVec2 hills[4] = {
            {cx - r * 0.66f, cy + r * 0.56f},
            {cx - r * 0.15f, cy + r * 0.02f},
            {cx + r * 0.18f, cy + r * 0.32f},
            {cx + r * 0.66f, cy - r * 0.14f}
        };
        draw.AddPolyline(hills, 4, col, 0, t);
        break;
    }
    case Icon::Prefab: {
        // Stacked diamond / prefab cube
        const ImVec2 pts[4] = {
            {cx, cy - r * 0.78f}, {cx + r * 0.78f, cy}, {cx, cy + r * 0.78f}, {cx - r * 0.78f, cy}
        };
        draw.AddPolyline(pts, 4, col, ImDrawFlags_Closed, t);
        draw.AddCircleFilled({cx, cy}, r * 0.20f, col);
        break;
    }
    case Icon::Scene: {
        // Clapperboard / film slate
        draw.AddRect({cx - r * 0.76f, cy - r * 0.64f}, {cx + r * 0.76f, cy + r * 0.68f}, col, 1.5f, 0, t);
        draw.AddLine({cx - r * 0.76f, cy - r * 0.22f}, {cx + r * 0.76f, cy - r * 0.22f}, col, t);
        draw.AddLine({cx - r * 0.32f, cy - r * 0.64f}, {cx - r * 0.10f, cy - r * 0.22f}, col, t);
        draw.AddLine({cx + r * 0.16f, cy - r * 0.64f}, {cx + r * 0.38f, cy - r * 0.22f}, col, t);
        break;
    }
    case Icon::Script: {
        // Code brackets < / >
        draw.AddLine({cx - r * 0.38f, cy - r * 0.45f}, {cx - r * 0.80f, cy}, col, t * 1.1f);
        draw.AddLine({cx - r * 0.80f, cy}, {cx - r * 0.38f, cy + r * 0.45f}, col, t * 1.1f);
        draw.AddLine({cx + r * 0.38f, cy - r * 0.45f}, {cx + r * 0.80f, cy}, col, t * 1.1f);
        draw.AddLine({cx + r * 0.80f, cy}, {cx + r * 0.38f, cy + r * 0.45f}, col, t * 1.1f);
        draw.AddLine({cx + r * 0.16f, cy - r * 0.58f}, {cx - r * 0.16f, cy + r * 0.58f}, col, t);
        break;
    }
    case Icon::Flashlight: {
        // Diagonal flashlight + beam
        draw.AddLine({cx - r * 0.65f, cy + r * 0.65f}, {cx + r * 0.18f, cy - r * 0.18f}, col, t * 2.0f);
        draw.AddLine({cx + r * 0.05f, cy - r * 0.42f}, {cx + r * 0.42f, cy - r * 0.05f}, col, t * 1.3f);
        draw.AddLine({cx + r * 0.35f, cy - r * 0.68f}, {cx + r * 0.72f, cy - r * 0.72f}, col, t);
        draw.AddLine({cx + r * 0.68f, cy - r * 0.35f}, {cx + r * 0.72f, cy - r * 0.72f}, col, t);
        break;
    }
    case Icon::Settings: {
        // Gear icon
        draw.AddCircle({cx, cy}, r * 0.38f, col, 16, t * 1.1f);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * 0.78539816f;
            const float c = std::cos(a), s = std::sin(a);
            draw.AddLine({cx + c * r * 0.52f, cy + s * r * 0.52f},
                         {cx + c * r * 0.84f, cy + s * r * 0.84f}, col, t * 1.45f);
        }
        break;
    }
    case Icon::Transform: {
        // 3D axes tripod
        draw.AddLine({cx, cy + r * 0.12f}, {cx, cy - r * 0.78f}, col, t * 1.1f);
        draw.AddLine({cx, cy + r * 0.12f}, {cx + r * 0.74f, cy + r * 0.62f}, col, t * 1.1f);
        draw.AddLine({cx, cy + r * 0.12f}, {cx - r * 0.74f, cy + r * 0.62f}, col, t * 1.1f);
        break;
    }
    case Icon::Collider: {
        // Bounding box with corner brackets
        const float o = r * 0.74f, s = r * 0.36f;
        draw.AddLine({cx - o, cy - o}, {cx - o + s, cy - o}, col, t);
        draw.AddLine({cx - o, cy - o}, {cx - o, cy - o + s}, col, t);
        draw.AddLine({cx + o, cy - o}, {cx + o - s, cy - o}, col, t);
        draw.AddLine({cx + o, cy - o}, {cx + o, cy - o + s}, col, t);
        draw.AddLine({cx - o, cy + o}, {cx - o + s, cy + o}, col, t);
        draw.AddLine({cx - o, cy + o}, {cx - o, cy + o - s}, col, t);
        draw.AddLine({cx + o, cy + o}, {cx + o - s, cy + o}, col, t);
        draw.AddLine({cx + o, cy + o}, {cx + o, cy + o - s}, col, t);
        break;
    }
    default: break;
    }
}

inline void DrawCheckerboard(ImDrawList& draw, ImVec2 pMin, ImVec2 pMax, float cellSize = 8.0f, float rounding = 3.0f) {
    draw.PushClipRect(pMin, pMax, true);
    draw.AddRectFilled(pMin, pMax, IM_COL32(34, 37, 44, 255), rounding);
    const ImU32 light = IM_COL32(52, 56, 66, 255);
    const int cols = static_cast<int>(std::ceil((pMax.x - pMin.x) / cellSize));
    const int rows = static_cast<int>(std::ceil((pMax.y - pMin.y) / cellSize));
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (((r + c) & 1) == 0) continue;
            const ImVec2 a{pMin.x + c * cellSize, pMin.y + r * cellSize};
            const ImVec2 b{std::min(a.x + cellSize, pMax.x), std::min(a.y + cellSize, pMax.y)};
            draw.AddRectFilled(a, b, light);
        }
    }
    draw.PopClipRect();
}

inline void Surface(ImDrawList& draw, ImVec2 p, ImVec2 size, const char* label, Kind kind, State state, Icon icon = Icon::None) {
    const auto pal = ZealUI::BuildPalette();
    const bool primary = (kind == Kind::Primary);
    const bool playBtn = (kind == Kind::Play);
    const bool danger = (kind == Kind::Destructive);
    const bool isToggle = (kind == Kind::Toggle);
    const bool selected = state.selected;

    const float x = p.x, y = p.y, w = size.x, h = size.y;
    const float rounding = std::min(pal.rounding, h * 0.5f);
    const auto toU32 = [](ImVec4 c) { return ImGui::GetColorU32(c); };

    ImVec4 fill = pal.bgButton;
    ImVec4 border = pal.borderSubtle;
    ImVec4 textColor = pal.textPrimary;
    bool drawBorder = true;

    if (playBtn) {
        fill = state.pressed ? pal.playGreenActive : state.hovered ? pal.playGreenHover : pal.playGreen;
        border = ZealUI::MixColor(pal.playGreen, {1, 1, 1, 1}, 0.2f, 0.7f);
        textColor = {1.0f, 1.0f, 1.0f, 1.0f};
    } else if (primary) {
        fill = state.pressed ? pal.accentActive : state.hovered ? pal.accentHover : pal.accent;
        border = pal.accentBorder;
        textColor = {1.0f, 1.0f, 1.0f, 1.0f};
    } else if (danger) {
        fill = state.pressed ? ZealUI::ScaleColor(pal.dangerFill, 0.8f, 1.0f)
             : state.hovered ? pal.dangerHover : pal.dangerFill;
        border = state.hovered ? ZealUI::MixColor(pal.dangerBorder, {1, 1, 1, 1}, 0.15f, 1.0f) : pal.dangerBorder;
        textColor = pal.dangerText;
    } else if (selected) {
        fill = state.hovered ? pal.accentSoftHover : pal.accentSoft;
        border = pal.accent;
        textColor = {1.0f, 1.0f, 1.0f, 1.0f};
    } else if (kind == Kind::Utility || kind == Kind::Icon) {
        if (state.pressed) {
            fill = pal.bgButtonActive;
            border = pal.borderSubtle;
        } else if (state.hovered) {
            fill = pal.bgButtonHover;
            border = pal.borderStrong;
        } else {
            fill = {0, 0, 0, 0};
            drawBorder = false;
        }
        textColor = state.hovered ? pal.textPrimary : pal.textSecondary;
    } else if (isToggle) {
        fill = state.pressed ? pal.bgButtonActive : state.hovered ? pal.bgButtonHover : pal.bgCard;
        border = state.hovered ? pal.borderStrong : pal.borderSubtle;
        textColor = state.hovered ? pal.textPrimary : pal.textSecondary;
    } else { // Secondary
        fill = state.pressed ? pal.bgButtonActive : state.hovered ? pal.bgButtonHover : pal.bgButton;
        border = state.hovered ? pal.borderStrong : pal.borderSubtle;
    }

    if (state.disabled) {
        fill.w *= 0.45f;
        border.w *= 0.35f;
        textColor.w *= 0.42f;
    }

    if (fill.w > 0.001f) {
        draw.AddRectFilled({x, y}, {x + w, y + h}, toU32(fill), rounding);
    }
    if (drawBorder && border.w > 0.001f) {
        draw.AddRect({x, y}, {x + w, y + h}, toU32(border), rounding, 0, 1.0f);
    }

    // Subtle bottom accent bar on active toggles
    if (selected && !primary && !playBtn) {
        draw.AddRectFilled({x + 4.0f, y + h - 2.0f}, {x + w - 4.0f, y + h}, toU32(pal.accent), 1.0f);
    }

    // Clean focus outline
    if (state.focused && !state.disabled) {
        draw.AddRect({x - 1.0f, y - 1.0f}, {x + w + 1.0f, y + h + 1.0f}, toU32(pal.accentHover), rounding + 1.0f, 0, 1.2f);
    }

    // Measure label
    const char* end = label ? label : "";
    if (label) {
        while (*end && !(end[0] == '#' && end[1] == '#')) ++end;
    }
    const bool hasLabel = label && (end > label);
    const bool hasIcon = (icon != Icon::None);
    const float iconSize = std::min(14.0f, h * 0.56f);
    const float gap = (hasIcon && hasLabel) ? 6.0f : 0.0f;
    const ImVec2 text = hasLabel ? ImGui::CalcTextSize(label, end) : ImVec2{0, 0};
    const float totalW = (hasIcon ? iconSize : 0.0f) + gap + text.x;
    const float startX = x + (w - totalW) * 0.5f;
    const float pressY = state.pressed ? 0.5f : 0.0f;

    if (hasIcon) {
        const ImVec2 iconCenter{startX + iconSize * 0.5f, y + h * 0.5f + pressY};
        DrawIcon(draw, icon, iconCenter, iconSize, toU32(textColor));
    }
    if (hasLabel) {
        const ImVec2 at{startX + (hasIcon ? iconSize + gap : 0.0f), y + (h - text.y) * 0.5f + pressY};
        const ImVec4 clip{x + 3.0f, y, x + w - 3.0f, y + h};
        draw.AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, toU32(textColor), label, end, 0.0f, &clip);
    }
}

inline bool Button(const char* label, ImVec2 size = {}, Kind kind = Kind::Secondary, bool selected = false, Icon icon = Icon::None) {
    ImVec2 finalSize = size;
    if (finalSize.x <= 0.0f || finalSize.y <= 0.0f) {
        const char* end = label;
        while (*end && !(end[0] == '#' && end[1] == '#')) ++end;
        const ImVec2 text = (end > label) ? ImGui::CalcTextSize(label, end) : ImVec2{0, 0};
        const auto& style = ImGui::GetStyle();
        const float iconExtra = (icon != Icon::None) ? (end > label ? 20.0f : 14.0f) : 0.0f;
        if (finalSize.x <= 0.0f) finalSize.x = text.x + iconExtra + style.FramePadding.x * 2.4f;
        if (finalSize.y <= 0.0f) finalSize.y = std::max(26.0f, ImGui::GetFrameHeight());
    }

    const auto p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_Text, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_Border, {0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_NavCursor, {0, 0, 0, 0});
    const bool result = ImGui::Button(label, finalSize);
    ImGui::PopStyleColor(6);
    const auto max = ImGui::GetItemRectMax();
    State state{
        ImGui::IsItemHovered(),
        ImGui::IsItemActive(),
        ImGui::IsItemFocused(),
        selected,
        (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0
    };
    Surface(*ImGui::GetWindowDrawList(), p, {max.x - p.x, max.y - p.y}, label, kind, state, icon);
    return result;
}

inline bool IconButton(const char* id, Icon icon, const char* tooltip = nullptr, ImVec2 size = {28.0f, 28.0f},
                       Kind kind = Kind::Icon, bool selected = false) {
    const bool clicked = Button(id, size, kind, selected, icon);
    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

inline bool SmallButton(const char* label, Icon icon = Icon::None) {
    return Button(label, {0.0f, 22.0f}, Kind::Utility, false, icon);
}

inline bool ToggleSwitch(const char* id, bool* v) {
    const auto pal = ZealUI::BuildPalette();
    const float height = 18.0f;
    const float width = 34.0f;
    const float radius = height * 0.5f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {width, height});
    if (pressed) *v = !*v;
    const bool hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();

    ImVec4 bg = *v ? (hovered ? pal.accentHover : pal.accent)
                   : (hovered ? pal.bgButtonHover : pal.bgInput);
    ImVec4 border = *v ? pal.accentBorder : pal.borderStrong;
    draw->AddRectFilled(p, {p.x + width, p.y + height}, ImGui::GetColorU32(bg), radius);
    draw->AddRect(p, {p.x + width, p.y + height}, ImGui::GetColorU32(border), radius, 0, 1.0f);

    const float knobX = *v ? (p.x + width - radius) : (p.x + radius);
    draw->AddCircleFilled({knobX, p.y + radius}, radius - 2.5f, IM_COL32(245, 247, 250, 255), 16);
    return pressed;
}

inline void PropertyLabel(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ZealUI::BuildPalette().textSecondary, "%s", label);
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
}

inline bool DrawVec3Row(const char* label, glm::vec3& values, float resetValue = 0.0f,
                        float speed = 0.05f, float min = 0.0f, float max = 0.0f,
                        const char* format = "%.3f", bool* outActivated = nullptr) {
    bool changed = false;
    if (outActivated) *outActivated = false;
    ImGui::PushID(label);
    PropertyLabel(label);

    const float spacing = 4.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float itemW = std::max(32.0f, (avail - spacing * 2.0f) / 3.0f);
    const float frameH = ImGui::GetFrameHeight();
    const ImU32 axisColors[3] = {
        IM_COL32(224, 62, 68, 255),  // X Red
        IM_COL32(62, 184, 96, 255),  // Y Green
        IM_COL32(60, 134, 232, 255)  // Z Blue
    };
    const char* axisIds[3] = {"##X", "##Y", "##Z"};
    const char* axisNames[3] = {"X", "Y", "Z"};
    float* ptrs[3] = {&values.x, &values.y, &values.z};

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {spacing, 4.0f});
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        // Thin clickable axis reset strip on the left edge of the numeric input
        const float barW = 4.0f;
        auto* draw = ImGui::GetWindowDrawList();
        ImGui::SetNextItemWidth(itemW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {barW + 5.0f, ImGui::GetStyle().FramePadding.y});
        if (ImGui::DragFloat(axisIds[i], ptrs[i], speed, min, max, format)) {
            changed = true;
        }
        if (ImGui::IsItemActivated() && outActivated) {
            *outActivated = true;
        }
        ImGui::PopStyleVar();
        // Right-click numeric field to reset this axis quickly
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            *ptrs[i] = resetValue;
            changed = true;
            if (outActivated) *outActivated = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            ImGui::SetTooltip("%s: %.3f (%s)", axisNames[i], *ptrs[i],
                              ZealUI::TR("Right-click to reset", "Clic derecho para resetear"));
        }
        draw->AddRectFilled({p.x + 1.0f, p.y + 1.0f}, {p.x + barW + 1.0f, p.y + frameH - 1.0f},
                            axisColors[i], 2.0f, ImDrawFlags_RoundCornersLeft);
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

struct ComponentCardResult {
    bool open = false;
    bool toggledEnabled = false;
    bool resetClicked = false;
    bool removeClicked = false;
};

inline ComponentCardResult BeginComponentCard(const char* id, const char* title, Icon icon,
                                              bool* enabled = nullptr, bool defaultOpen = true,
                                              bool canReset = false, bool canRemove = false) {
    ComponentCardResult res{};
    const auto pal = ZealUI::BuildPalette();
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.0f, 5.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgCard);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.borderSubtle);

    auto* storage = ImGui::GetStateStorage();
    const ImGuiID openKey = ImGui::GetID("##CardOpen");
    bool isOpen = storage->GetBool(openKey, defaultOpen);

    // Header strip
    const float headerH = 30.0f;
    const float availW = ImGui::GetContentRegionAvail().x;
    const ImVec2 headerPos = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = pal.rounding;
    const ImDrawFlags headerCorners = isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll;
    draw->AddRectFilled(headerPos, {headerPos.x + availW, headerPos.y + headerH},
                        ImGui::GetColorU32(pal.bgCardHeader), rounding, headerCorners);
    draw->AddRect(headerPos, {headerPos.x + availW, headerPos.y + headerH},
                  ImGui::GetColorU32(pal.borderSubtle), rounding, headerCorners, 1.0f);

    // Collapse arrow + icon + title interactive area
    const float rightReserved = (canReset || canRemove) ? 30.0f : 6.0f;
    const float checkOffset = enabled ? 26.0f : 0.0f;

    // Caret arrow
    const ImVec2 arrowCenter{headerPos.x + 13.0f, headerPos.y + headerH * 0.5f};
    const ImU32 mutedCol = ImGui::GetColorU32(pal.textSecondary);
    if (isOpen) {
        draw->AddTriangleFilled({arrowCenter.x - 4.0f, arrowCenter.y - 2.0f},
                                {arrowCenter.x + 4.0f, arrowCenter.y - 2.0f},
                                {arrowCenter.x, arrowCenter.y + 3.0f}, mutedCol);
    } else {
        draw->AddTriangleFilled({arrowCenter.x - 2.0f, arrowCenter.y - 4.0f},
                                {arrowCenter.x + 3.0f, arrowCenter.y},
                                {arrowCenter.x - 2.0f, arrowCenter.y + 4.0f}, mutedCol);
    }

    // Optional Enabled checkbox inside header
    if (enabled) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {1.5f, 1.5f});
        const float cbH = ImGui::GetFontSize() + 3.0f;
        ImGui::SetCursorScreenPos({headerPos.x + 24.0f, headerPos.y + (headerH - cbH) * 0.5f});
        if (ImGui::Checkbox("##Enabled", enabled)) {
            res.toggledEnabled = true;
        }
        ImGui::PopStyleVar();
    }

    const float iconX = headerPos.x + 28.0f + checkOffset;
    if (icon != Icon::None) {
        DrawIcon(*draw, icon, {iconX + 6.0f, headerPos.y + headerH * 0.5f}, 14.0f, ImGui::GetColorU32(pal.textSecondary));
    }
    const float textX = iconX + (icon != Icon::None ? 19.0f : 0.0f);
    const ImVec2 textSize = ImGui::CalcTextSize(title);
    draw->AddText({textX, headerPos.y + (headerH - textSize.y) * 0.5f}, ImGui::GetColorU32(pal.textPrimary), title);

    // Clickable region for toggling open/close (avoiding checkbox and menu button)
    const float toggleStart = enabled ? (headerPos.x + 48.0f) : headerPos.x;
    ImGui::SetCursorScreenPos({toggleStart, headerPos.y});
    if (ImGui::InvisibleButton("##HeaderToggle", {std::max(20.0f, headerPos.x + availW - rightReserved - toggleStart), headerH})) {
        isOpen = !isOpen;
        storage->SetBool(openKey, isOpen);
    }
    // Also allow clicking the caret directly when enabled checkbox is present
    if (enabled) {
        ImGui::SetCursorScreenPos(headerPos);
        if (ImGui::InvisibleButton("##CaretToggle", {22.0f, headerH})) {
            isOpen = !isOpen;
            storage->SetBool(openKey, isOpen);
        }
    }

    // Optional "..." menu button on the right
    if (canReset || canRemove) {
        ImGui::SetCursorScreenPos({headerPos.x + availW - 26.0f, headerPos.y + 3.0f});
        if (IconButton("##CardMenu", Icon::More, ZealUI::TR("Component options", "Opciones del componente"), {22.0f, 24.0f})) {
            ImGui::OpenPopup("##CardContext");
        }
        if (ImGui::BeginPopup("##CardContext")) {
            if (canReset && ImGui::MenuItem(ZealUI::TR("Reset", "Restablecer"))) res.resetClicked = true;
            if (canRemove && ImGui::MenuItem(ZealUI::TR("Remove Component", "Quitar componente"))) res.removeClicked = true;
            ImGui::EndPopup();
        }
    }

    ImGui::SetCursorScreenPos({headerPos.x, headerPos.y + headerH - 1.0f});
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();

    res.open = isOpen;
    if (isOpen) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgCard);
        ImGui::PushStyleColor(ImGuiCol_Border, pal.borderSubtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 3.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
        ImGui::BeginChild("##CardBody", {availW, 0.0f},
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    } else {
        ImGui::SetCursorScreenPos({headerPos.x, headerPos.y + headerH});
        ImGui::Dummy({0.0f, 4.0f});
        ImGui::PopID();
    }
    return res;
}

inline void EndComponentCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::Spacing();
    ImGui::PopID();
}

} // namespace RebelUI
