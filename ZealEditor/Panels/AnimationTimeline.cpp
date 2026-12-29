#include "AnimationPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace AnimationWidgets;

namespace
{

constexpr float kLeftGutterWidth = 178.0f;
constexpr float kRulerHeight = 26.0f;
constexpr float kRowHeight = 22.0f;
constexpr float kDiamondRadius = 5.0f;
constexpr float kTangentArmPx = 36.0f;
constexpr float kTangentHandleRadius = 4.5f;

enum class TimelineViewMode
{
    DopeSheet = 0,
    Curves = 1
};

struct SelectedKeyRef
{
    std::string track;
    int keyIndex = -1;

    bool operator==(const SelectedKeyRef& other) const
    {
        return track == other.track && keyIndex == other.keyIndex;
    }
};

struct DragKeySnapshot
{
    std::string track;
    int keyIndex = -1;
    float origTime = 0.0f;
    float origValue = 0.0f;
};

struct TimelineState
{
    TimelineViewMode viewMode = TimelineViewMode::DopeSheet;

    float viewStart = 0.0f;
    float viewDuration = 1.0f;
    bool viewInitialized = false;

    float dopeScrollY = 0.0f;

    float curveVerticalZoom = 1.0f;
    float curveVerticalPan = 0.0f;

    bool groupOpenRig = true;
    bool groupOpenFace = true;
    bool groupOpenVoice = true;
    bool groupOpenEvents = true;

    bool showAxisX = true;
    bool showAxisY = true;
    bool showAxisZ = true;

    std::vector<SelectedKeyRef> selection;

    bool boxSelecting = false;
    ImVec2 boxStart{ 0.0f, 0.0f };
    ImVec2 boxEnd{ 0.0f, 0.0f };

    bool draggingKeys = false;
    bool draggingCurveValues = false;
    float dragAnchorTime = 0.0f;
    float dragAnchorValue = 0.0f;
    std::vector<DragKeySnapshot> dragSnapshots;

    bool draggingTangent = false;
    std::string tangentTrack;
    int tangentKeyIndex = -1;
    bool tangentIsOut = true;

    bool scrubbingRuler = false;
    int selectedEvent = -1;
    bool draggingEvent = false;

    bool draggingDopeScrollbar = false;
    float dopeScrollDragStartY = 0.0f;
    float dopeScrollDragStartVal = 0.0f;
};

struct TimelineContext
{
    StudioClip& clip;
    AnimationRig& rig;
    float& cursor;
    float& zoom;
    std::string& activeTrack;
    int& selectedKey;
    int& selectedControl;
    bool& playing;
    bool& loop;
    TimelineState& state;
    const ZealUI::ThemePalette& pal;
    std::function<void()> onMark;
    std::function<void()> onPushUndo;
    std::function<void()> onTogglePlay;
    std::function<void()> onStop;
    std::function<void(const std::string&)> onSelectTrack;
};

std::unordered_map<const AnimationPanel*, TimelineState> gTimelineStates;

ImU32 AxisColorU32(int axis)
{
    switch (axis)
    {
        case 0:
            return IM_COL32(224, 62, 68, 255); // X #E03E44
        case 1:
            return IM_COL32(62, 184, 96, 255); // Y #3EB860
        case 2:
            return IM_COL32(60, 134, 232, 255); // Z #3C86E8
        default:
            return IM_COL32(224, 224, 224, 255);
    }
}

ImU32 ColorWithAlpha(ImVec4 color, float alpha)
{
    color.w = std::clamp(alpha, 0.0f, 1.0f);
    return ImGui::GetColorU32(color);
}

void DrawDiamond(ImDrawList* draw, ImVec2 center, float radius, ImU32 fillCol, ImU32 borderCol = 0)
{
    const ImVec2 pts[4] = {
        { center.x, center.y - radius },
        { center.x + radius, center.y },
        { center.x, center.y + radius },
        { center.x - radius, center.y }
    };

    draw->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], fillCol);

    if (borderCol != 0)
    {
        draw->AddQuad(pts[0], pts[1], pts[2], pts[3], borderCol, 1.25f);
    }
}

AnimationCurve* ResolveCurve(StudioClip& clip, const std::string& trackName)
{
    if (trackName == "@voice")
    {
        return &clip.corrections;
    }

    auto it = clip.tracks.find(trackName);
    return it != clip.tracks.end() ? &it->second : nullptr;
}

const AnimationCurve* ResolveCurve(const StudioClip& clip, const std::string& trackName)
{
    if (trackName == "@voice")
    {
        return &clip.corrections;
    }

    auto it = clip.tracks.find(trackName);
    return it != clip.tracks.end() ? &it->second : nullptr;
}

bool ExtractVec3Base(const std::string& trackName, std::string& outBase, int& outAxis)
{
    if (trackName.size() < 3 || trackName[trackName.size() - 2] != '.')
    {
        return false;
    }

    const char c = trackName.back();

    if (c == 'X')
    {
        outAxis = 0;
    }
    else if (c == 'Y')
    {
        outAxis = 1;
    }
    else if (c == 'Z')
    {
        outAxis = 2;
    }
    else
    {
        return false;
    }

    outBase = trackName.substr(0, trackName.size() - 2);
    return true;
}

bool IsFacialTrack(const AnimationRig& rig, const std::string& trackName)
{
    for (const RigControl& control : rig.controls)
    {
        if (trackName == control.name || trackName.rfind(control.name + ".", 0) == 0)
        {
            return control.facial || !control.shape.empty();
        }
    }

    return false;
}

float ComputeAutoSlope(const std::vector<CurveKey>& keys, std::size_t index)
{
    if (keys.size() < 2)
    {
        return 0.0f;
    }

    const float minSpan = ZealConstants::Animation::MinKeySpan;

    if (index == 0)
    {
        const float dt = std::max(keys[1].time - keys[0].time, minSpan);
        return (keys[1].value - keys[0].value) / dt;
    }

    if (index + 1 >= keys.size())
    {
        const float dt = std::max(keys[index].time - keys[index - 1].time, minSpan);
        return (keys[index].value - keys[index - 1].value) / dt;
    }

    const float dt = std::max(keys[index + 1].time - keys[index - 1].time, minSpan);
    return (keys[index + 1].value - keys[index - 1].value) / dt;
}

float ResolveKeyOutSlope(const std::vector<CurveKey>& keys, std::size_t idx)
{
    const CurveKey& key = keys[idx];

    if (idx + 1 >= keys.size())
    {
        return key.hasCustomTangent && key.tangentMode == KeyTangent::Free ? key.outTangent : 0.0f;
    }

    const float span = std::max(keys[idx + 1].time - key.time, ZealConstants::Animation::MinKeySpan);

    if (!key.hasCustomTangent)
    {
        return ComputeAutoSlope(keys, idx);
    }

    switch (key.tangentMode)
    {
        case KeyTangent::Free:
            return key.outTangent;
        case KeyTangent::Flat:
            return 0.0f;
        case KeyTangent::Linear:
            return (keys[idx + 1].value - key.value) / span;
        case KeyTangent::Auto:
        case KeyTangent::Step:
        default:
            return ComputeAutoSlope(keys, idx);
    }
}

float ResolveKeyInSlope(const std::vector<CurveKey>& keys, std::size_t idx)
{
    const CurveKey& key = keys[idx];

    if (idx == 0)
    {
        return key.hasCustomTangent && key.tangentMode == KeyTangent::Free ? key.inTangent : 0.0f;
    }

    const float span = std::max(key.time - keys[idx - 1].time, ZealConstants::Animation::MinKeySpan);

    if (!key.hasCustomTangent)
    {
        return ComputeAutoSlope(keys, idx);
    }

    switch (key.tangentMode)
    {
        case KeyTangent::Free:
            return key.inTangent;
        case KeyTangent::Flat:
            return 0.0f;
        case KeyTangent::Linear:
            return (key.value - keys[idx - 1].value) / span;
        case KeyTangent::Auto:
        case KeyTangent::Step:
        default:
            return ComputeAutoSlope(keys, idx);
    }
}

bool IsKeySelected(const TimelineState& state, const std::string& trackName, int keyIndex)
{
    for (const SelectedKeyRef& ref : state.selection)
    {
        if (ref.track == trackName && ref.keyIndex == keyIndex)
        {
            return true;
        }
    }

    return false;
}

void SyncPrimarySelection(TimelineContext& ctx)
{
    if (ctx.state.selection.empty())
    {
        ctx.selectedKey = -1;
        return;
    }

    for (const SelectedKeyRef& ref : ctx.state.selection)
    {
        if (ref.track == ctx.activeTrack)
        {
            ctx.selectedKey = ref.keyIndex;
            return;
        }
    }

    const SelectedKeyRef& first = ctx.state.selection.front();
    ctx.onSelectTrack(first.track);
    ctx.selectedKey = first.keyIndex;
}

void PruneSelection(TimelineContext& ctx)
{
    auto& sel = ctx.state.selection;
    sel.erase(
        std::remove_if(sel.begin(), sel.end(),
                       [&](const SelectedKeyRef& ref)
                       {
                           const AnimationCurve* curve = ResolveCurve(ctx.clip, ref.track);
                           return !curve || ref.keyIndex < 0 || ref.keyIndex >= static_cast<int>(curve->keys.size());
                       }),
        sel.end());

    if (ctx.state.selectedEvent >= static_cast<int>(ctx.clip.events.size()))
    {
        ctx.state.selectedEvent = -1;
    }

    if (sel.empty() && ctx.selectedKey >= 0)
    {
        const AnimationCurve* curve = ResolveCurve(ctx.clip, ctx.activeTrack);

        if (curve && ctx.selectedKey < static_cast<int>(curve->keys.size()))
        {
            sel.push_back({ ctx.activeTrack, ctx.selectedKey });
        }
        else
        {
            ctx.selectedKey = -1;
        }
    }
}

void SelectSingleKey(TimelineContext& ctx, const std::string& trackName, int keyIndex)
{
    ctx.state.selection.clear();
    ctx.state.selection.push_back({ trackName, keyIndex });
    ctx.onSelectTrack(trackName);
    ctx.selectedKey = keyIndex;
}

void ToggleKeySelection(TimelineContext& ctx, const std::string& trackName, int keyIndex)
{
    SelectedKeyRef ref{ trackName, keyIndex };
    auto it = std::find(ctx.state.selection.begin(), ctx.state.selection.end(), ref);

    if (it != ctx.state.selection.end())
    {
        ctx.state.selection.erase(it);
    }
    else
    {
        ctx.state.selection.push_back(ref);
    }

    SyncPrimarySelection(ctx);
}

CurveKey* GetPrimarySelectedKey(TimelineContext& ctx, std::string* outTrack = nullptr, int* outIndex = nullptr)
{
    if (ctx.state.selection.empty())
    {
        return nullptr;
    }

    const SelectedKeyRef* target = &ctx.state.selection.front();

    for (const SelectedKeyRef& ref : ctx.state.selection)
    {
        if (ref.track == ctx.activeTrack)
        {
            target = &ref;
            break;
        }
    }

    AnimationCurve* curve = ResolveCurve(ctx.clip, target->track);

    if (!curve || target->keyIndex < 0 || target->keyIndex >= static_cast<int>(curve->keys.size()))
    {
        return nullptr;
    }

    if (outTrack)
    {
        *outTrack = target->track;
    }

    if (outIndex)
    {
        *outIndex = target->keyIndex;
    }

    return &curve->keys[static_cast<std::size_t>(target->keyIndex)];
}

void EnsureValidViewRange(TimelineContext& ctx)
{
    const float duration = std::max(0.05f, ctx.clip.duration);

    if (!ctx.state.viewInitialized)
    {
        ctx.state.viewStart = 0.0f;
        ctx.state.viewDuration = duration / std::max(1.0f, ctx.zoom);
        ctx.state.viewInitialized = true;
    }

    const float minSpan = std::max(0.05f, 2.0f / std::max(1, ctx.clip.fps));
    const float maxSpan = std::max(duration * 1.25f, minSpan);
    ctx.state.viewDuration = std::clamp(ctx.state.viewDuration, minSpan, maxSpan);

    const float maxStart = std::max(0.0f, duration - ctx.state.viewDuration * 0.25f);
    ctx.state.viewStart = std::clamp(ctx.state.viewStart, -duration * 0.1f, maxStart);
    ctx.zoom = std::clamp(duration / std::max(ctx.state.viewDuration, minSpan), 1.0f, 32.0f);
}

float TimeToScreenX(float time, float originX, float width, const TimelineState& state)
{
    const float pad = 10.0f;
    const float usable = std::max(1.0f, width - pad * 2.0f);
    const float norm = (time - state.viewStart) / std::max(0.0001f, state.viewDuration);
    return originX + pad + norm * usable;
}

float ScreenXToTime(float screenX, float originX, float width, const TimelineState& state)
{
    const float pad = 10.0f;
    const float usable = std::max(1.0f, width - pad * 2.0f);
    const float norm = (screenX - originX - pad) / usable;
    return state.viewStart + norm * state.viewDuration;
}

void ZoomTimelineHorizontal(TimelineContext& ctx, float wheelDelta, float mouseScreenX, float originX, float width)
{
    const float duration = std::max(0.05f, ctx.clip.duration);
    const float minSpan = std::max(0.05f, 2.0f / std::max(1, ctx.clip.fps));
    const float maxSpan = std::max(duration * 1.25f, minSpan);

    const float pivotTime = ScreenXToTime(mouseScreenX, originX, width, ctx.state);
    const float factor = std::pow(0.86f, wheelDelta);
    const float nextSpan = std::clamp(ctx.state.viewDuration * factor, minSpan, maxSpan);
    const float ratio = (pivotTime - ctx.state.viewStart) / std::max(0.0001f, ctx.state.viewDuration);

    ctx.state.viewDuration = nextSpan;
    ctx.state.viewStart = pivotTime - ratio * nextSpan;
    EnsureValidViewRange(ctx);
}

bool CanInsertKey(const TimelineContext& ctx)
{
    return !ctx.activeTrack.empty() || !ctx.clip.tracks.empty() || !ctx.rig.controls.empty();
}

bool CanDeleteSelection(const TimelineContext& ctx)
{
    if (!ctx.state.selection.empty())
    {
        return true;
    }

    return ctx.state.selectedEvent >= 0 && ctx.state.selectedEvent < static_cast<int>(ctx.clip.events.size());
}

void InsertKeyAtCursor(TimelineContext& ctx)
{
    if (ctx.activeTrack.empty())
    {
        if (!ctx.clip.tracks.empty())
        {
            ctx.onSelectTrack(ctx.clip.tracks.begin()->first);
        }
        else if (!ctx.rig.controls.empty())
        {
            const int ctrlIdx = std::clamp(ctx.selectedControl, 0, static_cast<int>(ctx.rig.controls.size()) - 1);
            const RigControl& control = ctx.rig.controls[static_cast<std::size_t>(ctrlIdx)];
            ctx.onSelectTrack(control.name + (control.effector.empty() ? "" : ".X"));
        }
        else
        {
            return;
        }
    }

    if (ctx.activeTrack.empty())
    {
        return;
    }

    std::string vecBase;
    int vecAxis = -1;

    if (ctx.state.viewMode == TimelineViewMode::Curves && ExtractVec3Base(ctx.activeTrack, vecBase, vecAxis))
    {
        const char* suffixes[3] = { ".X", ".Y", ".Z" };
        const bool enabled[3] = { ctx.state.showAxisX, ctx.state.showAxisY, ctx.state.showAxisZ };
        bool insertedAny = false;

        for (int a = 0; a < 3; ++a)
        {
            if (!enabled[a])
            {
                continue;
            }

            const std::string tName = vecBase + suffixes[a];
            AnimationCurve& curve = ctx.clip.tracks[tName];
            const float val = curve.keys.empty() ? 0.0f : curve.Sample(ctx.cursor);
            curve.Set(ctx.cursor, val);
            insertedAny = true;
        }

        if (insertedAny)
        {
            ctx.onMark();
            return;
        }
    }

    AnimationCurve* curve = ResolveCurve(ctx.clip, ctx.activeTrack);

    if (!curve && ctx.activeTrack != "@voice")
    {
        curve = &ctx.clip.tracks[ctx.activeTrack];
    }

    if (!curve)
    {
        return;
    }

    const float value = curve->keys.empty() ? 0.0f : curve->Sample(ctx.cursor);
    curve->Set(ctx.cursor, value);
    ctx.onMark();

    for (int i = 0; i < static_cast<int>(curve->keys.size()); ++i)
    {
        if (std::abs(curve->keys[static_cast<std::size_t>(i)].time - ctx.cursor) <=
            ZealConstants::Animation::MinKeySpan * 2.0f)
        {
            SelectSingleKey(ctx, ctx.activeTrack, i);
            break;
        }
    }
}

void DeleteSelectedKeys(TimelineContext& ctx)
{
    if (ctx.state.selection.empty())
    {
        if (ctx.state.selectedEvent >= 0 && ctx.state.selectedEvent < static_cast<int>(ctx.clip.events.size()))
        {
            ctx.clip.events.erase(ctx.clip.events.begin() + ctx.state.selectedEvent);
            ctx.state.selectedEvent = -1;
            ctx.onMark();
        }

        return;
    }

    std::unordered_map<std::string, std::vector<int>> byTrack;

    for (const SelectedKeyRef& ref : ctx.state.selection)
    {
        byTrack[ref.track].push_back(ref.keyIndex);
    }

    bool removedAny = false;

    for (auto& pair : byTrack)
    {
        AnimationCurve* curve = ResolveCurve(ctx.clip, pair.first);

        if (!curve)
        {
            continue;
        }

        auto& indices = pair.second;
        std::sort(indices.begin(), indices.end(), std::greater<int>());
        indices.erase(std::unique(indices.begin(), indices.end()), indices.end());

        for (int idx : indices)
        {
            if (idx >= 0 && idx < static_cast<int>(curve->keys.size()))
            {
                curve->keys.erase(curve->keys.begin() + idx);
                removedAny = true;
            }
        }
    }

    ctx.state.selection.clear();
    ctx.selectedKey = -1;

    if (removedAny)
    {
        ctx.onMark();
    }
}

void JumpToAdjacentKey(TimelineContext& ctx, bool forward)
{
    std::vector<float> times;

    if (const AnimationCurve* active = ResolveCurve(ctx.clip, ctx.activeTrack); active && !active->keys.empty())
    {
        for (const CurveKey& k : active->keys)
        {
            times.push_back(k.time);
        }
    }
    else
    {
        for (const auto& pair : ctx.clip.tracks)
        {
            for (const CurveKey& k : pair.second.keys)
            {
                times.push_back(k.time);
            }
        }
    }

    if (times.empty())
    {
        return;
    }

    std::sort(times.begin(), times.end());
    const float eps = ZealConstants::Animation::MinKeySpan;

    if (forward)
    {
        auto it = std::upper_bound(times.begin(), times.end(), ctx.cursor + eps);

        if (it != times.end())
        {
            ctx.onStop();
            ctx.cursor = *it;
        }
    }
    else
    {
        auto it = std::lower_bound(times.begin(), times.end(), ctx.cursor - eps);

        if (it != times.begin())
        {
            ctx.onStop();
            ctx.cursor = *std::prev(it);
        }
    }
}

void HandleTimelineShortcuts(TimelineContext& ctx, bool timelineHoveredOrFocused, bool animationFocused)
{
    const ImGuiIO& io = ImGui::GetIO();

    if (io.WantTextInput || ImGui::IsAnyItemActive())
    {
        return;
    }

    if ((timelineHoveredOrFocused || animationFocused) && !io.KeyCtrl && !io.KeyAlt &&
        (ImGui::IsKeyPressed(ImGuiKey_I, false) || ImGui::IsKeyPressed(ImGuiKey_K, false)))
    {
        if (CanInsertKey(ctx))
        {
            ctx.onPushUndo();
            InsertKeyAtCursor(ctx);
        }
    }

    if (!timelineHoveredOrFocused)
    {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
    {
        if (CanDeleteSelection(ctx))
        {
            ctx.onPushUndo();
            DeleteSelectedKeys(ctx);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true))
    {
        if (io.KeyShift)
        {
            JumpToAdjacentKey(ctx, false);
        }
        else
        {
            ctx.onStop();
            const float step = 1.0f / static_cast<float>(std::max(1, ctx.clip.fps));
            ctx.cursor = std::max(0.0f, ctx.cursor - step);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true))
    {
        if (io.KeyShift)
        {
            JumpToAdjacentKey(ctx, true);
        }
        else
        {
            ctx.onStop();
            const float step = 1.0f / static_cast<float>(std::max(1, ctx.clip.fps));
            ctx.cursor = std::min(ctx.clip.duration, ctx.cursor + step);
        }
    }
}

void ApplyTangentModeToSelection(TimelineContext& ctx, KeyTangent mode)
{
    bool modified = false;

    for (const SelectedKeyRef& ref : ctx.state.selection)
    {
        AnimationCurve* curve = ResolveCurve(ctx.clip, ref.track);

        if (!curve || ref.keyIndex < 0 || ref.keyIndex >= static_cast<int>(curve->keys.size()))
        {
            continue;
        }

        const std::size_t idx = static_cast<std::size_t>(ref.keyIndex);
        CurveKey& key = curve->keys[idx];

        if (mode == KeyTangent::Free && (!key.hasCustomTangent || key.tangentMode != KeyTangent::Free))
        {
            key.inTangent = ResolveKeyInSlope(curve->keys, idx);
            key.outTangent = ResolveKeyOutSlope(curve->keys, idx);
        }
        else if (mode == KeyTangent::Flat)
        {
            key.inTangent = 0.0f;
            key.outTangent = 0.0f;
        }

        key.tangentMode = mode;
        key.hasCustomTangent = true;
        modified = true;
    }

    if (modified)
    {
        ctx.onMark();
    }
}

void DrawTimelineHeader(TimelineContext& ctx)
{
    const float btnH = 24.0f;

    // Compact merged Transport controls on the left
    if (RebelUI::IconButton("##AnimPlay", ctx.playing ? RebelUI::Icon::Pause : RebelUI::Icon::Play,
                            ctx.playing ? TR("Pause (Space)", "Pausa (Espacio)")
                                        : TR("Play (Space)", "Reproducir (Espacio)"),
                            { 28.0f, btnH }, ctx.playing ? RebelUI::Kind::Play : RebelUI::Kind::Secondary))
    {
        ctx.onTogglePlay();
    }

    ImGui::SameLine(0.0f, 3.0f);

    if (RebelUI::IconButton("##AnimStop", RebelUI::Icon::Stop, TR("Stop", "Detener"), { 26.0f, btnH }))
    {
        ctx.onStop();
        ctx.cursor = 0.0f;
    }

    ImGui::SameLine(0.0f, 3.0f);

    if (RebelUI::Button(TR("Loop", "Bucle"), { 48.0f, btnH }, RebelUI::Kind::Toggle, ctx.loop))
    {
        ctx.loop = !ctx.loop;
    }

    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    const int curFrame = static_cast<int>(std::round(ctx.cursor * static_cast<float>(ctx.clip.fps)));
    ImGui::TextColored(ctx.playing ? ctx.pal.playGreen : ctx.pal.textSecondary, "F %d | %.2f / %.2fs", curFrame,
                       ctx.cursor, ctx.clip.duration);

    ImGui::SameLine(0.0f, 10.0f);

    // Mode toggle: Dope Sheet | Curves
    if (RebelUI::Button(TR("Dope Sheet", "Hoja de tiempos"), { 104.0f, btnH }, RebelUI::Kind::Toggle,
                        ctx.state.viewMode == TimelineViewMode::DopeSheet))
    {
        ctx.state.viewMode = TimelineViewMode::DopeSheet;
    }

    ImGui::SameLine(0.0f, 3.0f);

    if (RebelUI::Button(TR("Curves", "Curvas"), { 68.0f, btnH }, RebelUI::Kind::Toggle,
                        ctx.state.viewMode == TimelineViewMode::Curves))
    {
        ctx.state.viewMode = TimelineViewMode::Curves;
    }

    ImGui::SameLine(0.0f, 8.0f);

    // Track selector
    ImGui::SetNextItemWidth(140.0f);
    const char* trackPreview = ctx.activeTrack.empty()
                                   ? TR("Select track...", "Elegir pista...")
                                   : (ctx.activeTrack == "@voice" ? TR("Voice", "Voz") : ctx.activeTrack.c_str());

    if (ImGui::BeginCombo("##TimelineTrackCombo", trackPreview))
    {
        for (const auto& item : ctx.clip.tracks)
        {
            if (ImGui::Selectable(item.first.c_str(), item.first == ctx.activeTrack))
            {
                ctx.onSelectTrack(item.first);
            }
        }

        if (ctx.clip.tracks.empty() && !ctx.rig.controls.empty())
        {
            for (const RigControl& control : ctx.rig.controls)
            {
                const std::string tName = control.name + (control.effector.empty() ? "" : ".X");

                if (ImGui::Selectable(tName.c_str(), tName == ctx.activeTrack))
                {
                    ctx.onSelectTrack(tName);
                }
            }
        }

        if (!ctx.clip.analysis.keys.empty() || !ctx.clip.corrections.keys.empty() || !ctx.clip.voice.empty())
        {
            if (ImGui::Selectable(TR("Voice correction", "Corrección de voz"), ctx.activeTrack == "@voice"))
            {
                ctx.onSelectTrack("@voice");
            }
        }

        ImGui::EndCombo();
    }

    ImGui::SameLine(0.0f, 6.0f);

    // + Key (Primary)
    const bool canKey = CanInsertKey(ctx);
    ImGui::BeginDisabled(!canKey);

    if (RebelUI::Button(TR("Key", "Clave"), { 0.0f, btnH }, RebelUI::Kind::Primary, false, RebelUI::Icon::Plus))
    {
        InsertKeyAtCursor(ctx);
    }

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::SetTooltip("%s", TR("Insert keyframe at playhead (I / K)", "Insertar clave en el cursor (I / K)"));
    }

    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 4.0f);

    // + Event
    if (RebelUI::Button(TR("Event", "Evento"), { 0.0f, btnH }, RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus))
    {
        ctx.clip.events.push_back({ ctx.cursor, "Event" });
        ctx.state.selectedEvent = static_cast<int>(ctx.clip.events.size()) - 1;
        ctx.onMark();
    }

    // Per-key tangent mode & value controls when a key is selected
    std::string primaryTrack;
    int primaryIdx = -1;
    CurveKey* primaryKey = GetPrimarySelectedKey(ctx, &primaryTrack, &primaryIdx);

    if (primaryKey)
    {
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ctx.pal.textSecondary, "%s", TR("Tangent", "Tangente"));
        ImGui::SameLine(0.0f, 4.0f);

        int modeIdx = primaryKey->hasCustomTangent ? static_cast<int>(primaryKey->tangentMode)
                                                   : (ctx.clip.tracks.count(primaryTrack) &&
                                                              ctx.clip.tracks.at(primaryTrack).interpolation == 0
                                                          ? static_cast<int>(KeyTangent::Step)
                                                      : ctx.clip.tracks.count(primaryTrack) &&
                                                              ctx.clip.tracks.at(primaryTrack).interpolation == 1
                                                          ? static_cast<int>(KeyTangent::Linear)
                                                          : static_cast<int>(KeyTangent::Auto));

        const char* tangentItems = TR("Step\0Linear\0Auto\0Flat\0Free\0", "Escalón\0Lineal\0Auto\0Plano\0Libre\0");
        ImGui::SetNextItemWidth(82.0f);

        if (ImGui::Combo("##KeyTangentMode", &modeIdx, tangentItems))
        {
            ApplyTangentModeToSelection(ctx, static_cast<KeyTangent>(std::clamp(modeIdx, 0, 4)));
        }

        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetNextItemWidth(64.0f);

        if (ImGui::DragFloat("##KeyValEdit", &primaryKey->value, 0.01f, 0.0f, 0.0f, "%.3f"))
        {
            ctx.onMark();
        }

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        {
            ImGui::SetTooltip("%s", TR("Selected key value", "Valor de la clave seleccionada"));
        }

        ImGui::SameLine(0.0f, 4.0f);

        if (RebelUI::IconButton("##DeleteSelectedKeys", RebelUI::Icon::Trash,
                                TR("Delete selected key(s) (Del)", "Eliminar clave(s) (Supr)"), { 26.0f, btnH },
                                RebelUI::Kind::Destructive))
        {
            DeleteSelectedKeys(ctx);
        }
    }

    // Right-aligned Fit / Reset View button (never overlaps Trash; wraps cleanly on narrow windows)
    const float fitBtnW = 26.0f;
    const float prevRightLocal = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX();
    const float rightEdgeLocal = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    const float targetFitX = rightEdgeLocal - fitBtnW;

    if (targetFitX >= prevRightLocal + 6.0f)
    {
        ImGui::SameLine(targetFitX);
    }

    if (RebelUI::IconButton("##FitTimelineView", RebelUI::Icon::Refresh,
                            TR("Fit timeline to clip", "Ajustar línea de tiempo al clip"), { fitBtnW, btnH },
                            RebelUI::Kind::Icon))
    {
        ctx.state.viewStart = 0.0f;
        ctx.state.viewDuration = std::max(0.05f, ctx.clip.duration);
        ctx.state.curveVerticalZoom = 1.0f;
        ctx.state.curveVerticalPan = 0.0f;
        EnsureValidViewRange(ctx);
    }
}

float ChooseMajorTickStep(float viewDuration, float canvasWidth, int fps)
{
    const float targetTicks = std::max(3.0f, canvasWidth / 76.0f);
    const float rawStep = viewDuration / targetTicks;
    const float frameStep = 1.0f / static_cast<float>(std::max(1, fps));

    const float candidates[] = {
        frameStep,
        frameStep * 2.0f,
        frameStep * 5.0f,
        frameStep * 10.0f,
        0.25f,
        0.5f,
        1.0f,
        2.0f,
        5.0f,
        10.0f,
        30.0f,
        60.0f
    };

    for (float c : candidates)
    {
        if (c >= rawStep)
        {
            return c;
        }
    }

    return std::max(1.0f, std::ceil(rawStep));
}

void DrawTimeRuler(TimelineContext& ctx, ImVec2 origin, float totalWidth)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float gutterW = std::min(kLeftGutterWidth, totalWidth * 0.42f);
    const float rulerX = origin.x + gutterW;
    const float rulerW = std::max(40.0f, totalWidth - gutterW);
    const ImVec2 rulerMin{ rulerX, origin.y };
    const ImVec2 rulerMax{ rulerX + rulerW, origin.y + kRulerHeight };

    // Left corner cell (frame / FPS readout)
    draw->AddRectFilled(origin, { rulerX, rulerMax.y }, ImGui::GetColorU32(ctx.pal.bgCardHeader));
    draw->AddLine({ origin.x, rulerMax.y - 1.0f }, { rulerX, rulerMax.y - 1.0f },
                  ImGui::GetColorU32(ctx.pal.borderSubtle));
    draw->AddLine({ rulerX - 1.0f, origin.y }, { rulerX - 1.0f, rulerMax.y },
                  ImGui::GetColorU32(ctx.pal.borderSubtle));

    char cornerBuf[64]{};
    const int curFrame = static_cast<int>(std::round(ctx.cursor * static_cast<float>(ctx.clip.fps)));
    std::snprintf(cornerBuf, sizeof(cornerBuf), "F %d  (%d fps)", curFrame, ctx.clip.fps);
    draw->AddText({ origin.x + 8.0f, origin.y + (kRulerHeight - ImGui::GetFontSize()) * 0.5f },
                  ImGui::GetColorU32(ctx.pal.textSecondary), cornerBuf);

    // Ruler background
    draw->AddRectFilled(rulerMin, rulerMax, ImGui::GetColorU32(ctx.pal.bgInput));
    draw->AddLine({ rulerMin.x, rulerMax.y - 1.0f }, { rulerMax.x, rulerMax.y - 1.0f },
                  ImGui::GetColorU32(ctx.pal.borderSubtle));

    draw->PushClipRect(rulerMin, rulerMax, true);

    // Clip duration active range shading
    const float clipStartX = TimeToScreenX(0.0f, rulerX, rulerW, ctx.state);
    const float clipEndX = TimeToScreenX(ctx.clip.duration, rulerX, rulerW, ctx.state);

    if (clipEndX < rulerMax.x)
    {
        draw->AddRectFilled({ std::max(rulerMin.x, clipEndX), rulerMin.y }, rulerMax,
                            ColorWithAlpha(ctx.pal.bgMenu, 0.55f));
    }

    if (clipStartX > rulerMin.x)
    {
        draw->AddRectFilled(rulerMin, { std::min(rulerMax.x, clipStartX), rulerMax.y },
                            ColorWithAlpha(ctx.pal.bgMenu, 0.55f));
    }

    // Major & minor tick marks
    const float majorStep = ChooseMajorTickStep(ctx.state.viewDuration, rulerW, ctx.clip.fps);
    const float minorStep = majorStep * 0.25f;
    const float firstTick = std::floor(ctx.state.viewStart / majorStep) * majorStep;
    const float viewEnd = ctx.state.viewStart + ctx.state.viewDuration;
    const ImU32 minorCol = ImGui::GetColorU32(ctx.pal.borderSubtle);
    const ImU32 majorCol = ImGui::GetColorU32(ctx.pal.borderStrong);
    const ImU32 labelCol = ImGui::GetColorU32(ctx.pal.textMuted);

    for (float t = firstTick; t <= viewEnd + majorStep; t += majorStep)
    {
        const float x = TimeToScreenX(t, rulerX, rulerW, ctx.state);

        if (x >= rulerMin.x - 40.0f && x <= rulerMax.x + 40.0f)
        {
            draw->AddLine({ x, rulerMax.y - 10.0f }, { x, rulerMax.y }, majorCol, 1.0f);

            char tickLabel[32]{};
            const int frame = static_cast<int>(std::round(t * static_cast<float>(ctx.clip.fps)));

            if (majorStep < 0.5f)
            {
                std::snprintf(tickLabel, sizeof(tickLabel), "%df", frame);
            }
            else
            {
                std::snprintf(tickLabel, sizeof(tickLabel), "%.2gs", std::abs(t) < 1e-4f ? 0.0f : t);
            }

            draw->AddText({ x + 3.0f, rulerMin.y + 3.0f }, labelCol, tickLabel);
        }

        for (int sub = 1; sub < 4; ++sub)
        {
            const float st = t + minorStep * static_cast<float>(sub);
            const float sx = TimeToScreenX(st, rulerX, rulerW, ctx.state);

            if (sx >= rulerMin.x && sx <= rulerMax.x)
            {
                draw->AddLine({ sx, rulerMax.y - 5.0f }, { sx, rulerMax.y }, minorCol, 1.0f);
            }
        }
    }

    // Maya-style keyframe ticks along the bottom of the ruler
    const ImU32 tickSoft = ImGui::GetColorU32(ZealUI::MixColor(ctx.pal.accent, ctx.pal.textSecondary, 0.35f, 0.85f));
    const ImU32 tickActive = ImGui::GetColorU32(ctx.pal.accent);

    for (const auto& pair : ctx.clip.tracks)
    {
        const bool isActive = (pair.first == ctx.activeTrack);
        const ImU32 col = isActive ? tickActive : tickSoft;
        const float tickH = isActive ? 8.0f : 5.0f;

        for (const CurveKey& key : pair.second.keys)
        {
            const float kx = TimeToScreenX(key.time, rulerX, rulerW, ctx.state);

            if (kx >= rulerMin.x && kx <= rulerMax.x)
            {
                draw->AddLine({ kx, rulerMax.y - tickH }, { kx, rulerMax.y - 1.0f }, col, isActive ? 2.0f : 1.0f);
            }
        }
    }

    // Clickable AnimationEvent markers in warnAmber
    const ImVec2 mousePos = ImGui::GetMousePos();
    const bool mouseInRuler = mousePos.x >= rulerMin.x && mousePos.x <= rulerMax.x && mousePos.y >= rulerMin.y &&
                              mousePos.y <= rulerMax.y;
    int hoveredEvent = -1;

    for (int i = 0; i < static_cast<int>(ctx.clip.events.size()); ++i)
    {
        const AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(i)];
        const float ex = TimeToScreenX(ev.time, rulerX, rulerW, ctx.state);

        if (ex < rulerMin.x - 10.0f || ex > rulerMax.x + 10.0f)
        {
            continue;
        }

        const bool isSel = (i == ctx.state.selectedEvent);
        const bool isHov = mouseInRuler && std::abs(mousePos.x - ex) <= 7.0f;

        if (isHov)
        {
            hoveredEvent = i;
        }

        const ImU32 amberCol = ImGui::GetColorU32(ctx.pal.warnAmber);
        const ImU32 outlineCol = ImGui::GetColorU32(isSel || isHov ? ctx.pal.textPrimary : ctx.pal.bgInput);

        // Vertical tick + top flag
        draw->AddLine({ ex, rulerMin.y + 8.0f }, { ex, rulerMax.y }, amberCol, isSel ? 2.0f : 1.5f);
        const ImVec2 flag[4] = {
            { ex, rulerMin.y + 2.0f },
            { ex + 8.0f, rulerMin.y + 5.5f },
            { ex, rulerMin.y + 9.0f },
            { ex - 2.0f, rulerMin.y + 5.5f }
        };
        draw->AddQuadFilled(flag[0], flag[1], flag[2], flag[3], amberCol);
        draw->AddQuad(flag[0], flag[1], flag[2], flag[3], outlineCol, 1.0f);
    }

    // Sleek downward pointer playhead cap near bottom of ruler (never covers 0f tick label or event flags)
    const float playheadX = TimeToScreenX(ctx.cursor, rulerX, rulerW, ctx.state);

    if (playheadX >= rulerMin.x - 8.0f && playheadX <= rulerMax.x + 8.0f)
    {
        const ImU32 accentCol = ImGui::GetColorU32(ctx.pal.accent);
        const ImU32 borderCol = ImGui::GetColorU32(ctx.pal.accentBorder);
        const float capTop = rulerMax.y - 9.0f;
        const float capMid = rulerMax.y - 4.0f;
        const float capBot = rulerMax.y;
        const float halfW = 5.0f;

        const ImVec2 pts[5] = {
            { playheadX - halfW, capTop },
            { playheadX + halfW, capTop },
            { playheadX + halfW, capMid },
            { playheadX, capBot },
            { playheadX - halfW, capMid }
        };

        draw->AddConvexPolyFilled(pts, 5, accentCol);
        draw->AddPolyline(pts, 5, borderCol, ImDrawFlags_Closed, 1.0f);
    }

    draw->PopClipRect();

    // Ruler interaction hitbox
    ImGui::SetCursorScreenPos(rulerMin);
    ImGui::InvisibleButton("##TimeRulerHitbox", { rulerW, kRulerHeight });

    if (hoveredEvent >= 0 && ImGui::IsItemHovered())
    {
        const AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(hoveredEvent)];
        ImGui::SetTooltip("%s (%.3f s)", ev.name.empty() ? TR("Event", "Evento") : ev.name.c_str(), ev.time);
    }

    if (ImGui::IsItemHovered() && std::abs(ImGui::GetIO().MouseWheel) > 0.001f)
    {
        ZoomTimelineHorizontal(ctx, ImGui::GetIO().MouseWheel, mousePos.x, rulerX, rulerW);
    }

    if (ImGui::IsItemActivated())
    {
        if (hoveredEvent >= 0)
        {
            ctx.onStop();
            ctx.state.selectedEvent = hoveredEvent;
            ctx.state.draggingEvent = true;
            ctx.state.scrubbingRuler = false;
            ctx.cursor = ctx.clip.events[static_cast<std::size_t>(hoveredEvent)].time;
        }
        else
        {
            ctx.onStop();
            ctx.state.scrubbingRuler = true;
            ctx.state.draggingEvent = false;
        }
    }

    if (ctx.state.draggingEvent && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        if (ctx.state.selectedEvent >= 0 && ctx.state.selectedEvent < static_cast<int>(ctx.clip.events.size()))
        {
            float t = std::clamp(ScreenXToTime(mousePos.x, rulerX, rulerW, ctx.state), 0.0f, ctx.clip.duration);

            if (ImGui::GetIO().KeyCtrl)
            {
                t = std::round(t * static_cast<float>(ctx.clip.fps)) / static_cast<float>(ctx.clip.fps);
            }

            AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(ctx.state.selectedEvent)];

            if (std::abs(ev.time - t) > 1e-5f)
            {
                ev.time = t;
                ctx.cursor = t;
                ctx.onMark();
            }
        }
    }
    else if (ctx.state.scrubbingRuler && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        float t = std::clamp(ScreenXToTime(mousePos.x, rulerX, rulerW, ctx.state), 0.0f, ctx.clip.duration);

        if (ImGui::GetIO().KeyCtrl)
        {
            t = std::round(t * static_cast<float>(ctx.clip.fps)) / static_cast<float>(ctx.clip.fps);
        }

        ctx.cursor = t;
    }

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        ctx.state.scrubbingRuler = false;
        ctx.state.draggingEvent = false;
    }
}

void DrawEventPopupOrInlineInspector(TimelineContext& ctx)
{
    if (ctx.state.selectedEvent < 0 || ctx.state.selectedEvent >= static_cast<int>(ctx.clip.events.size()))
    {
        return;
    }

    AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(ctx.state.selectedEvent)];
    const ImVec2 barPos = ImGui::GetCursorScreenPos();
    const float barW = ImGui::GetContentRegionAvail().x;
    const float barH = 28.0f;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    draw->AddRectFilled(barPos, { barPos.x + barW, barPos.y + barH }, ImGui::GetColorU32(ctx.pal.bgCard));
    draw->AddRectFilled(barPos, { barPos.x + 3.0f, barPos.y + barH }, ImGui::GetColorU32(ctx.pal.warnAmber));
    draw->AddLine({ barPos.x, barPos.y + barH - 1.0f }, { barPos.x + barW, barPos.y + barH - 1.0f },
                  ImGui::GetColorU32(ctx.pal.borderSubtle));

    ImGui::SetCursorScreenPos({ barPos.x + 10.0f, barPos.y + 3.0f });
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ctx.pal.warnAmber, "%s", TR("Event", "Evento"));

    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetNextItemWidth(160.0f);

    if (EditName("##InlineEventName", ev.name))
    {
        ctx.onMark();
    }

    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetNextItemWidth(86.0f);

    if (ImGui::DragFloat("##InlineEventTime", &ev.time, 0.01f, 0.0f, ctx.clip.duration, "%.3f s",
                         ImGuiSliderFlags_AlwaysClamp))
    {
        ctx.cursor = ev.time;
        ctx.onMark();
    }

    ImGui::SameLine(0.0f, 8.0f);

    if (RebelUI::IconButton("##InlineDeleteEvent", RebelUI::Icon::Trash, TR("Delete event", "Eliminar evento"),
                            { 24.0f, 22.0f }, RebelUI::Kind::Destructive))
    {
        ctx.clip.events.erase(ctx.clip.events.begin() + ctx.state.selectedEvent);
        ctx.state.selectedEvent = -1;
        ctx.onMark();
    }

    ImGui::SameLine(0.0f, 4.0f);

    if (RebelUI::IconButton("##InlineCloseEvent", RebelUI::Icon::Close,
                            TR("Close event editor", "Cerrar editor de evento"), { 24.0f, 22.0f }, RebelUI::Kind::Icon))
    {
        ctx.state.selectedEvent = -1;
    }

    ImGui::SetCursorScreenPos({ barPos.x, barPos.y + barH });
}

struct DopeRow
{
    enum class Type
    {
        Summary,
        GroupHeader,
        Track,
        Events
    };

    Type type = Type::Track;
    std::string label;
    std::string trackName;
    bool* groupOpen = nullptr;
};

std::vector<DopeRow> BuildDopeSheetRows(TimelineContext& ctx)
{
    std::vector<DopeRow> rows;
    rows.push_back({ DopeRow::Type::Summary, TR("Summary", "Resumen"), "", nullptr });

    std::vector<std::string> rigTracks;
    std::vector<std::string> faceTracks;

    for (const auto& pair : ctx.clip.tracks)
    {
        if (IsFacialTrack(ctx.rig, pair.first))
        {
            faceTracks.push_back(pair.first);
        }
        else
        {
            rigTracks.push_back(pair.first);
        }
    }

    if (!rigTracks.empty())
    {
        rows.push_back({ DopeRow::Type::GroupHeader, TR("Rig", "Rig"), "", &ctx.state.groupOpenRig });

        if (ctx.state.groupOpenRig)
        {
            for (const std::string& name : rigTracks)
            {
                rows.push_back({ DopeRow::Type::Track, name, name, nullptr });
            }
        }
    }

    if (!faceTracks.empty())
    {
        rows.push_back({ DopeRow::Type::GroupHeader, TR("Face", "Cara"), "", &ctx.state.groupOpenFace });

        if (ctx.state.groupOpenFace)
        {
            for (const std::string& name : faceTracks)
            {
                rows.push_back({ DopeRow::Type::Track, name, name, nullptr });
            }
        }
    }

    const bool hasVoice =
        !ctx.clip.corrections.keys.empty() || !ctx.clip.analysis.keys.empty() || !ctx.clip.voice.empty();

    if (hasVoice)
    {
        rows.push_back({ DopeRow::Type::GroupHeader, TR("Voice", "Voz"), "", &ctx.state.groupOpenVoice });

        if (ctx.state.groupOpenVoice)
        {
            rows.push_back({ DopeRow::Type::Track, TR("Voice correction", "Corrección de voz"), "@voice", nullptr });
        }
    }

    if (!ctx.clip.events.empty())
    {
        rows.push_back({ DopeRow::Type::GroupHeader, TR("Events", "Eventos"), "", &ctx.state.groupOpenEvents });

        if (ctx.state.groupOpenEvents)
        {
            rows.push_back({ DopeRow::Type::Events, TR("Event markers", "Marcadores"), "", nullptr });
        }
    }

    return rows;
}

void BeginKeyDrag(TimelineContext& ctx, float anchorTime, float anchorValue, bool includeValues)
{
    ctx.state.draggingKeys = true;
    ctx.state.draggingCurveValues = includeValues;
    ctx.state.dragAnchorTime = anchorTime;
    ctx.state.dragAnchorValue = anchorValue;
    ctx.state.dragSnapshots.clear();

    for (const SelectedKeyRef& ref : ctx.state.selection)
    {
        const AnimationCurve* curve = ResolveCurve(ctx.clip, ref.track);

        if (curve && ref.keyIndex >= 0 && ref.keyIndex < static_cast<int>(curve->keys.size()))
        {
            const CurveKey& k = curve->keys[static_cast<std::size_t>(ref.keyIndex)];
            ctx.state.dragSnapshots.push_back({ ref.track, ref.keyIndex, k.time, k.value });
        }
    }
}

void UpdateKeyDrag(TimelineContext& ctx, float currentTime, float currentValue, bool snapFrame)
{
    if (!ctx.state.draggingKeys || ctx.state.dragSnapshots.empty())
    {
        return;
    }

    float dt = currentTime - ctx.state.dragAnchorTime;
    const float dv = ctx.state.draggingCurveValues ? (currentValue - ctx.state.dragAnchorValue) : 0.0f;

    if (snapFrame)
    {
        const float fps = static_cast<float>(std::max(1, ctx.clip.fps));
        dt = std::round(dt * fps) / fps;
    }

    // Clamp group dt upfront so relative key spacing is preserved at [0, clip.duration] boundaries
    float minOrigTime = ctx.state.dragSnapshots.front().origTime;
    float maxOrigTime = minOrigTime;

    for (const DragKeySnapshot& snap : ctx.state.dragSnapshots)
    {
        minOrigTime = std::min(minOrigTime, snap.origTime);
        maxOrigTime = std::max(maxOrigTime, snap.origTime);
    }

    const float minGroupDt = 0.0f - minOrigTime;
    const float maxGroupDt = ctx.clip.duration - maxOrigTime;

    if (minGroupDt <= maxGroupDt)
    {
        dt = std::clamp(dt, minGroupDt, maxGroupDt);
    }

    bool anyChanged = false;
    const float minSpan = ZealConstants::Animation::MinKeySpan;

    for (const DragKeySnapshot& snap : ctx.state.dragSnapshots)
    {
        AnimationCurve* curve = ResolveCurve(ctx.clip, snap.track);

        if (!curve || snap.keyIndex < 0 || snap.keyIndex >= static_cast<int>(curve->keys.size()))
        {
            continue;
        }

        const int idx = snap.keyIndex;
        float lower = 0.0f;
        float upper = ctx.clip.duration;

        if (idx > 0 && !IsKeySelected(ctx.state, snap.track, idx - 1))
        {
            lower = curve->keys[static_cast<std::size_t>(idx - 1)].time + minSpan;
        }

        if (idx + 1 < static_cast<int>(curve->keys.size()) && !IsKeySelected(ctx.state, snap.track, idx + 1))
        {
            upper = curve->keys[static_cast<std::size_t>(idx + 1)].time - minSpan;
        }

        if (lower <= upper)
        {
            const float targetTime = std::clamp(snap.origTime + dt, lower, upper);
            CurveKey& key = curve->keys[static_cast<std::size_t>(idx)];

            if (std::abs(key.time - targetTime) > 1e-5f)
            {
                key.time = targetTime;
                anyChanged = true;
            }
        }

        if (ctx.state.draggingCurveValues)
        {
            CurveKey& key = curve->keys[static_cast<std::size_t>(idx)];
            const float targetVal = snap.origValue + dv;

            if (std::abs(key.value - targetVal) > 1e-5f)
            {
                key.value = targetVal;
                anyChanged = true;
            }
        }
    }

    // Keep each affected curve sorted and enforce minimum span between co-dragged keys
    std::set<std::string> touchedTracks;

    for (const DragKeySnapshot& snap : ctx.state.dragSnapshots)
    {
        touchedTracks.insert(snap.track);
    }

    for (const std::string& tName : touchedTracks)
    {
        AnimationCurve* curve = ResolveCurve(ctx.clip, tName);

        if (!curve)
        {
            continue;
        }

        for (std::size_t i = 1; i < curve->keys.size(); ++i)
        {
            if (curve->keys[i].time <= curve->keys[i - 1].time + minSpan * 0.5f)
            {
                curve->keys[i].time = std::min(ctx.clip.duration, curve->keys[i - 1].time + minSpan);
            }
        }
    }

    if (anyChanged)
    {
        if (CurveKey* primary = GetPrimarySelectedKey(ctx))
        {
            ctx.cursor = primary->time;
        }

        ctx.onMark();
    }
}

void DrawDopeSheet(TimelineContext& ctx, ImVec2 origin, ImVec2 size)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float gutterW = std::min(kLeftGutterWidth, size.x * 0.42f);
    const float laneX = origin.x + gutterW;
    const float laneW = std::max(40.0f, size.x - gutterW);
    const float bodyH = std::max(24.0f, size.y);

    const ImVec2 gutterMin = origin;
    const ImVec2 gutterMax{ laneX, origin.y + bodyH };
    const ImVec2 laneMin{ laneX, origin.y };
    const ImVec2 laneMax{ laneX + laneW, origin.y + bodyH };

    const std::vector<DopeRow> rows = BuildDopeSheetRows(ctx);
    const float contentH = static_cast<float>(rows.size()) * kRowHeight;
    const float maxScrollY = std::max(0.0f, contentH - bodyH);
    ctx.state.dopeScrollY = std::clamp(ctx.state.dopeScrollY, 0.0f, maxScrollY);

    // Backgrounds
    draw->AddRectFilled(gutterMin, gutterMax, ImGui::GetColorU32(ctx.pal.bgCard));
    draw->AddRectFilled(laneMin, laneMax, ImGui::GetColorU32(ctx.pal.bgInput));

    // Vertical grid lines in lane
    draw->PushClipRect(laneMin, laneMax, true);
    const float majorStep = ChooseMajorTickStep(ctx.state.viewDuration, laneW, ctx.clip.fps);
    const float firstTick = std::floor(ctx.state.viewStart / majorStep) * majorStep;
    const float viewEnd = ctx.state.viewStart + ctx.state.viewDuration;
    const ImU32 gridCol = ColorWithAlpha(ctx.pal.borderSubtle, 0.42f);

    for (float t = firstTick; t <= viewEnd + majorStep; t += majorStep)
    {
        const float gx = TimeToScreenX(t, laneX, laneW, ctx.state);

        if (gx >= laneMin.x && gx <= laneMax.x)
        {
            draw->AddLine({ gx, laneMin.y }, { gx, laneMax.y }, gridCol, 1.0f);
        }
    }

    // Clip duration boundary shade
    const float clipEndX = TimeToScreenX(ctx.clip.duration, laneX, laneW, ctx.state);

    if (clipEndX < laneMax.x)
    {
        draw->AddRectFilled({ std::max(laneMin.x, clipEndX), laneMin.y }, laneMax,
                            ColorWithAlpha(ctx.pal.bgMenu, 0.48f));
    }

    draw->PopClipRect();

    // Collect unique summary key times across all tracks
    std::vector<float> summaryTimes;

    for (const auto& pair : ctx.clip.tracks)
    {
        for (const CurveKey& k : pair.second.keys)
        {
            const bool exists = std::any_of(summaryTimes.begin(), summaryTimes.end(),
                                            [&](float t)
                                            {
                                                return std::abs(t - k.time) <= ZealConstants::Animation::MinKeySpan;
                                            });

            if (!exists)
            {
                summaryTimes.push_back(k.time);
            }
        }
    }

    std::sort(summaryTimes.begin(), summaryTimes.end());

    const ImVec2 mousePos = ImGui::GetMousePos();
    const bool hasScrollbar = contentH > bodyH + 0.5f;
    const float sbTrackW = 9.0f;
    const float sbTrackX = laneMax.x - sbTrackW;
    const float sbPadY = 2.0f;
    const float sbTrackH = std::max(16.0f, bodyH - sbPadY * 2.0f);
    const float sbThumbH = hasScrollbar ? std::clamp((bodyH / contentH) * sbTrackH, 20.0f, sbTrackH) : sbTrackH;
    const float sbRatio = maxScrollY > 0.0f ? (ctx.state.dopeScrollY / maxScrollY) : 0.0f;
    const float sbThumbY = laneMin.y + sbPadY + sbRatio * (sbTrackH - sbThumbH);
    const bool mouseInScrollbar = hasScrollbar && mousePos.x >= sbTrackX && mousePos.x <= laneMax.x &&
                                  mousePos.y >= laneMin.y && mousePos.y <= laneMax.y;
    const bool mouseInLane = !mouseInScrollbar && mousePos.x >= laneMin.x && mousePos.x <= laneMax.x &&
                             mousePos.y >= laneMin.y && mousePos.y <= laneMax.y;
    const bool mouseInGutter = mousePos.x >= gutterMin.x && mousePos.x <= gutterMax.x && mousePos.y >= gutterMin.y &&
                               mousePos.y <= gutterMax.y;

    // Hit tracking for keys / summary / events
    std::string hitTrack;
    int hitKeyIdx = -1;
    bool hitSummary = false;
    float hitSummaryTime = 0.0f;
    int hitEventIdx = -1;

    struct ScreenKeyPos
    {
        std::string track;
        int keyIndex = -1;
        ImVec2 pos{ 0.0f, 0.0f };
    };

    std::vector<ScreenKeyPos> visibleKeys;

    const ImU32 stripeAlt = ImGui::GetColorU32(ZealUI::LiftSurface(ctx.pal.bgInput, 0.015f));
    const ImU32 rowBorder = ColorWithAlpha(ctx.pal.borderSubtle, 0.35f);
    const ImU32 activeTint = ColorWithAlpha(ctx.pal.accentSoft, 0.45f);
    const ImU32 headerBg = ImGui::GetColorU32(ctx.pal.bgCardHeader);
    const ImU32 keyNormalCol = ImGui::GetColorU32(ctx.pal.textSecondary);
    const ImU32 keySelCol = ImGui::GetColorU32(ctx.pal.accent);
    const ImU32 keyHoverCol = ImGui::GetColorU32(ctx.pal.textPrimary);
    const ImU32 keySelBorder = ImGui::GetColorU32(ctx.pal.textPrimary);

    draw->PushClipRect(origin, { laneMax.x, laneMax.y }, true);

    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        const DopeRow& row = rows[r];
        const float y0 = origin.y + static_cast<float>(r) * kRowHeight - ctx.state.dopeScrollY;
        const float y1 = y0 + kRowHeight;

        if (y1 < origin.y || y0 > laneMax.y)
        {
            continue;
        }

        const float midY = (y0 + y1) * 0.5f;
        const bool isActiveRow = (row.type == DopeRow::Type::Track && row.trackName == ctx.activeTrack);

        // Row background in gutter + lane
        if (row.type == DopeRow::Type::Summary || row.type == DopeRow::Type::GroupHeader)
        {
            draw->AddRectFilled({ gutterMin.x, y0 }, { laneMax.x, y1 }, headerBg);
        }
        else if (isActiveRow)
        {
            draw->AddRectFilled({ gutterMin.x, y0 }, { laneMax.x, y1 }, activeTint);
        }
        else if ((r & 1) == 1)
        {
            draw->AddRectFilled({ laneMin.x, y0 }, { laneMax.x, y1 }, stripeAlt);
        }

        draw->AddLine({ gutterMin.x, y1 - 1.0f }, { laneMax.x, y1 - 1.0f }, rowBorder);

        // Gutter label
        if (row.type == DopeRow::Type::GroupHeader && row.groupOpen)
        {
            const ImVec2 arrowC{ gutterMin.x + 12.0f, midY };
            const ImU32 caretCol = ImGui::GetColorU32(ctx.pal.textSecondary);

            if (*row.groupOpen)
            {
                draw->AddTriangleFilled({ arrowC.x - 3.5f, arrowC.y - 2.0f }, { arrowC.x + 3.5f, arrowC.y - 2.0f },
                                        { arrowC.x, arrowC.y + 3.0f }, caretCol);
            }
            else
            {
                draw->AddTriangleFilled({ arrowC.x - 2.0f, arrowC.y - 3.5f }, { arrowC.x + 3.0f, arrowC.y },
                                        { arrowC.x - 2.0f, arrowC.y + 3.5f }, caretCol);
            }

            draw->AddText({ gutterMin.x + 22.0f, y0 + (kRowHeight - ImGui::GetFontSize()) * 0.5f },
                          ImGui::GetColorU32(ctx.pal.textPrimary), row.label.c_str());

            if (mouseInGutter && mousePos.y >= y0 && mousePos.y < y1 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                *row.groupOpen = !(*row.groupOpen);
            }
        }
        else
        {
            const float indent = (row.type == DopeRow::Type::Summary) ? 8.0f : 18.0f;
            const ImVec4 clipRect{ gutterMin.x + 4.0f, y0, gutterMax.x - 6.0f, y1 };
            const ImU32 txtCol = ImGui::GetColorU32(isActiveRow || row.type == DopeRow::Type::Summary
                                                        ? ctx.pal.textPrimary
                                                        : ctx.pal.textSecondary);

            // Axis color dot for Vec3 sub-tracks
            std::string vecBase;
            int vecAxis = -1;

            if (row.type == DopeRow::Type::Track && ExtractVec3Base(row.trackName, vecBase, vecAxis))
            {
                draw->AddCircleFilled({ gutterMin.x + 11.0f, midY }, 3.0f, AxisColorU32(vecAxis));
            }

            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                          { gutterMin.x + indent, y0 + (kRowHeight - ImGui::GetFontSize()) * 0.5f }, txtCol,
                          row.label.c_str(), nullptr, 0.0f, &clipRect);

            if (row.type == DopeRow::Type::Track && mouseInGutter && mousePos.y >= y0 && mousePos.y < y1 &&
                ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                ctx.onSelectTrack(row.trackName);
            }
        }

        // Lane diamonds
        draw->PushClipRect({ laneMin.x, std::max(laneMin.y, y0) }, { laneMax.x, std::min(laneMax.y, y1) }, true);

        if (row.type == DopeRow::Type::Summary)
        {
            for (float st : summaryTimes)
            {
                const float kx = TimeToScreenX(st, laneX, laneW, ctx.state);

                if (kx < laneMin.x - 8.0f || kx > laneMax.x + 8.0f)
                {
                    continue;
                }

                const bool hovered = mouseInLane && std::abs(mousePos.x - kx) <= 6.5f && std::abs(mousePos.y - midY) <= 6.5f;

                if (hovered)
                {
                    hitSummary = true;
                    hitSummaryTime = st;
                }

                DrawDiamond(draw, { kx, midY }, kDiamondRadius, hovered ? keyHoverCol : keySelCol,
                            ImGui::GetColorU32(ctx.pal.bgInput));
            }
        }
        else if (row.type == DopeRow::Type::Track)
        {
            const AnimationCurve* curve = ResolveCurve(ctx.clip, row.trackName);

            if (curve)
            {
                for (int k = 0; k < static_cast<int>(curve->keys.size()); ++k)
                {
                    const CurveKey& key = curve->keys[static_cast<std::size_t>(k)];
                    const float kx = TimeToScreenX(key.time, laneX, laneW, ctx.state);

                    if (kx < laneMin.x - 8.0f || kx > laneMax.x + 8.0f)
                    {
                        continue;
                    }

                    const ImVec2 kPos{ kx, midY };
                    visibleKeys.push_back({ row.trackName, k, kPos });

                    const bool selected = IsKeySelected(ctx.state, row.trackName, k);
                    const bool hovered =
                        mouseInLane && std::abs(mousePos.x - kx) <= 6.5f && std::abs(mousePos.y - midY) <= 6.5f;

                    if (hovered)
                    {
                        hitTrack = row.trackName;
                        hitKeyIdx = k;
                    }

                    const ImU32 fill = selected ? keySelCol : (hovered ? keyHoverCol : keyNormalCol);
                    const ImU32 border = selected ? keySelBorder : 0;
                    DrawDiamond(draw, kPos, kDiamondRadius, fill, border);
                }
            }
        }
        else if (row.type == DopeRow::Type::Events)
        {
            const ImU32 amberCol = ImGui::GetColorU32(ctx.pal.warnAmber);

            for (int e = 0; e < static_cast<int>(ctx.clip.events.size()); ++e)
            {
                const AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(e)];
                const float ex = TimeToScreenX(ev.time, laneX, laneW, ctx.state);

                if (ex < laneMin.x - 8.0f || ex > laneMax.x + 8.0f)
                {
                    continue;
                }

                const bool isSel = (e == ctx.state.selectedEvent);
                const bool hovered =
                    mouseInLane && std::abs(mousePos.x - ex) <= 6.5f && std::abs(mousePos.y - midY) <= 6.5f;

                if (hovered)
                {
                    hitEventIdx = e;
                }

                DrawDiamond(draw, { ex, midY }, kDiamondRadius, amberCol,
                            isSel || hovered ? ImGui::GetColorU32(ctx.pal.textPrimary) : 0);
            }
        }

        draw->PopClipRect();
    }

    // Gutter divider
    draw->AddLine({ laneX - 1.0f, origin.y }, { laneX - 1.0f, laneMax.y }, ImGui::GetColorU32(ctx.pal.borderSubtle));

    // Box selection overlay
    if (ctx.state.boxSelecting)
    {
        const ImVec2 bMin{ std::min(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                           std::min(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
        const ImVec2 bMax{ std::max(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                           std::max(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
        draw->AddRectFilled(bMin, bMax, ColorWithAlpha(ctx.pal.accentSoft, 0.35f));
        draw->AddRect(bMin, bMax, ImGui::GetColorU32(ctx.pal.accent), 0.0f, 0, 1.25f);
    }

    // Continuous playhead line in pal.accent
    const float playheadX = TimeToScreenX(ctx.cursor, laneX, laneW, ctx.state);

    if (playheadX >= laneMin.x && playheadX <= laneMax.x)
    {
        draw->AddLine({ playheadX, laneMin.y }, { playheadX, laneMax.y }, ImGui::GetColorU32(ctx.pal.accent), 2.0f);
    }

    // Subtle draggable vertical scrollbar thumb on the right edge when content overflows
    if (hasScrollbar)
    {
        draw->AddRectFilled({ sbTrackX, laneMin.y }, laneMax, ColorWithAlpha(ctx.pal.bgCard, 0.35f));

        const ImVec2 thumbMin{ sbTrackX + 1.5f, sbThumbY };
        const ImVec2 thumbMax{ laneMax.x - 1.5f, sbThumbY + sbThumbH };
        const bool thumbHovered = mousePos.x >= sbTrackX && mousePos.x <= laneMax.x && mousePos.y >= thumbMin.y &&
                                  mousePos.y <= thumbMax.y;
        const ImU32 thumbCol = ctx.state.draggingDopeScrollbar
                                   ? ImGui::GetColorU32(ctx.pal.accent)
                                   : (thumbHovered ? ImGui::GetColorU32(ctx.pal.textSecondary)
                                                   : ColorWithAlpha(ctx.pal.borderStrong, 0.78f));
        draw->AddRectFilled(thumbMin, thumbMax, thumbCol, 3.0f);
    }

    draw->PopClipRect();

    // Interactive lane hitbox
    ImGui::SetCursorScreenPos(laneMin);
    ImGui::InvisibleButton("##DopeSheetLane", { laneW, bodyH },
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);

    const bool laneHovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();

    // Wheel zoom (horizontal) or Shift+Wheel (vertical scroll)
    if ((laneHovered || mouseInGutter) && std::abs(io.MouseWheel) > 0.001f)
    {
        if (io.KeyShift || mouseInGutter)
        {
            ctx.state.dopeScrollY = std::clamp(ctx.state.dopeScrollY - io.MouseWheel * kRowHeight * 1.5f, 0.0f, maxScrollY);
        }
        else
        {
            ZoomTimelineHorizontal(ctx, io.MouseWheel, mousePos.x, laneX, laneW);
        }
    }

    // MMB pan
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
    {
        const float dtPan = -io.MouseDelta.x / std::max(1.0f, laneW - 20.0f) * ctx.state.viewDuration;
        ctx.state.viewStart += dtPan;
        ctx.state.dopeScrollY = std::clamp(ctx.state.dopeScrollY - io.MouseDelta.y, 0.0f, maxScrollY);
        EnsureValidViewRange(ctx);
    }

    // LMB click / drag / box-select / scrollbar drag
    if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        const float clickTime = ScreenXToTime(mousePos.x, laneX, laneW, ctx.state);

        if (mouseInScrollbar && hasScrollbar)
        {
            if (mousePos.y < sbThumbY || mousePos.y > sbThumbY + sbThumbH)
            {
                const float targetRatio =
                    std::clamp((mousePos.y - laneMin.y - sbPadY - sbThumbH * 0.5f) / std::max(1.0f, sbTrackH - sbThumbH),
                               0.0f, 1.0f);
                ctx.state.dopeScrollY = targetRatio * maxScrollY;
            }

            ctx.state.draggingDopeScrollbar = true;
            ctx.state.dopeScrollDragStartY = mousePos.y;
            ctx.state.dopeScrollDragStartVal = ctx.state.dopeScrollY;
        }
        else if (hitKeyIdx >= 0)
        {
            ctx.onStop();

            if (io.KeyShift)
            {
                ToggleKeySelection(ctx, hitTrack, hitKeyIdx);
            }
            else if (!IsKeySelected(ctx.state, hitTrack, hitKeyIdx))
            {
                SelectSingleKey(ctx, hitTrack, hitKeyIdx);
            }

            BeginKeyDrag(ctx, clickTime, 0.0f, false);
        }
        else if (hitSummary)
        {
            ctx.onStop();

            if (!io.KeyShift)
            {
                ctx.state.selection.clear();
            }

            for (const auto& pair : ctx.clip.tracks)
            {
                for (int k = 0; k < static_cast<int>(pair.second.keys.size()); ++k)
                {
                    if (std::abs(pair.second.keys[static_cast<std::size_t>(k)].time - hitSummaryTime) <=
                        ZealConstants::Animation::MinKeySpan)
                    {
                        SelectedKeyRef ref{ pair.first, k };

                        if (std::find(ctx.state.selection.begin(), ctx.state.selection.end(), ref) ==
                            ctx.state.selection.end())
                        {
                            ctx.state.selection.push_back(ref);
                        }
                    }
                }
            }

            SyncPrimarySelection(ctx);
            BeginKeyDrag(ctx, clickTime, 0.0f, false);
        }
        else if (hitEventIdx >= 0)
        {
            ctx.onStop();
            ctx.state.selectedEvent = hitEventIdx;
            ctx.state.draggingEvent = true;
            ctx.cursor = ctx.clip.events[static_cast<std::size_t>(hitEventIdx)].time;
        }
        else
        {
            if (!io.KeyShift)
            {
                ctx.state.selection.clear();
                ctx.selectedKey = -1;
            }

            ctx.state.boxSelecting = true;
            ctx.state.boxStart = mousePos;
            ctx.state.boxEnd = mousePos;
        }
    }

    if (ctx.state.draggingDopeScrollbar && ImGui::IsMouseDown(ImGuiMouseButton_Left) && hasScrollbar)
    {
        const float deltaY = mousePos.y - ctx.state.dopeScrollDragStartY;
        const float scrollDelta = deltaY / std::max(1.0f, sbTrackH - sbThumbH) * maxScrollY;
        ctx.state.dopeScrollY = std::clamp(ctx.state.dopeScrollDragStartVal + scrollDelta, 0.0f, maxScrollY);
    }
    else if (ctx.state.draggingKeys && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const float curTime = ScreenXToTime(mousePos.x, laneX, laneW, ctx.state);
        UpdateKeyDrag(ctx, curTime, 0.0f, io.KeyCtrl);
    }
    else if (ctx.state.draggingEvent && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
             ctx.state.selectedEvent >= 0 && ctx.state.selectedEvent < static_cast<int>(ctx.clip.events.size()))
    {
        float t = std::clamp(ScreenXToTime(mousePos.x, laneX, laneW, ctx.state), 0.0f, ctx.clip.duration);

        if (io.KeyCtrl)
        {
            t = std::round(t * static_cast<float>(ctx.clip.fps)) / static_cast<float>(ctx.clip.fps);
        }

        AnimationEvent& ev = ctx.clip.events[static_cast<std::size_t>(ctx.state.selectedEvent)];

        if (std::abs(ev.time - t) > 1e-5f)
        {
            ev.time = t;
            ctx.cursor = t;
            ctx.onMark();
        }
    }
    else if (ctx.state.boxSelecting)
    {
        ctx.state.boxEnd = mousePos;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            const ImVec2 bMin{ std::min(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                               std::min(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
            const ImVec2 bMax{ std::max(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                               std::max(ctx.state.boxStart.y, ctx.state.boxEnd.y) };

            for (const ScreenKeyPos& sk : visibleKeys)
            {
                if (sk.pos.x >= bMin.x && sk.pos.x <= bMax.x && sk.pos.y >= bMin.y && sk.pos.y <= bMax.y)
                {
                    SelectedKeyRef ref{ sk.track, sk.keyIndex };

                    if (std::find(ctx.state.selection.begin(), ctx.state.selection.end(), ref) ==
                        ctx.state.selection.end())
                    {
                        ctx.state.selection.push_back(ref);
                    }
                }
            }

            SyncPrimarySelection(ctx);
            ctx.state.boxSelecting = false;
        }
    }

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        ctx.state.draggingDopeScrollbar = false;
        ctx.state.draggingKeys = false;
        ctx.state.draggingCurveValues = false;
        ctx.state.dragSnapshots.clear();
        ctx.state.draggingEvent = false;
    }

    if (hitKeyIdx >= 0 && laneHovered)
    {
        if (const AnimationCurve* curve = ResolveCurve(ctx.clip, hitTrack))
        {
            const CurveKey& k = curve->keys[static_cast<std::size_t>(hitKeyIdx)];
            ImGui::SetTooltip("%s\n%.3f s  |  %.3f", hitTrack.c_str(), k.time, k.value);
        }
    }
}

struct CurveChannel
{
    std::string trackName;
    AnimationCurve* curve = nullptr;
    ImU32 color = 0;
    bool isPrimary = false;
};

void DrawCurveCanvas(TimelineContext& ctx, ImVec2 origin, ImVec2 size)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float gutterW = std::min(kLeftGutterWidth, size.x * 0.42f);
    const float canvasX = origin.x + gutterW;
    const float canvasW = std::max(40.0f, size.x - gutterW);
    const float canvasH = std::max(36.0f, size.y);

    const ImVec2 gutterMin = origin;
    const ImVec2 gutterMax{ canvasX, origin.y + canvasH };
    const ImVec2 canvasMin{ canvasX, origin.y };
    const ImVec2 canvasMax{ canvasX + canvasW, origin.y + canvasH };

    // Backgrounds
    draw->AddRectFilled(gutterMin, gutterMax, ImGui::GetColorU32(ctx.pal.bgCard));
    draw->AddRectFilled(canvasMin, canvasMax, ImGui::GetColorU32(ctx.pal.bgInput));

    // Resolve curves to display (simultaneous X/Y/Z for Vec3/IK tracks, or single scalar track)
    std::vector<CurveChannel> channels;
    std::string vecBase;
    int vecAxis = -1;
    const bool isVec3 = ExtractVec3Base(ctx.activeTrack, vecBase, vecAxis);

    if (isVec3)
    {
        const char* suffixes[3] = { ".X", ".Y", ".Z" };
        const bool enabled[3] = { ctx.state.showAxisX, ctx.state.showAxisY, ctx.state.showAxisZ };

        for (int a = 0; a < 3; ++a)
        {
            if (!enabled[a])
            {
                continue;
            }

            const std::string tName = vecBase + suffixes[a];

            if (AnimationCurve* c = ResolveCurve(ctx.clip, tName))
            {
                channels.push_back({ tName, c, AxisColorU32(a), tName == ctx.activeTrack });
            }
        }
    }
    else if (AnimationCurve* c = ResolveCurve(ctx.clip, ctx.activeTrack))
    {
        channels.push_back({ ctx.activeTrack, c, ImGui::GetColorU32(ctx.pal.accent), true });
    }

    // Gutter header: track title + X/Y/Z toggles for Vec3
    draw->PushClipRect(gutterMin, gutterMax, true);
    const std::string headerLabel = isVec3 ? vecBase
                                    : ctx.activeTrack.empty()
                                        ? std::string(TR("No track", "Sin pista"))
                                        : (ctx.activeTrack == "@voice" ? std::string(TR("Voice", "Voz")) : ctx.activeTrack);
    draw->AddText({ gutterMin.x + 8.0f, gutterMin.y + 6.0f }, ImGui::GetColorU32(ctx.pal.textPrimary),
                  headerLabel.c_str());

    if (isVec3)
    {
        ImGui::SetCursorScreenPos({ gutterMin.x + 8.0f, gutterMin.y + 24.0f });
        bool* flags[3] = { &ctx.state.showAxisX, &ctx.state.showAxisY, &ctx.state.showAxisZ };
        const char* labels[3] = { "X", "Y", "Z" };

        for (int a = 0; a < 3; ++a)
        {
            if (a > 0)
            {
                ImGui::SameLine(0.0f, 4.0f);
            }

            const ImVec2 p = ImGui::GetCursorScreenPos();

            if (RebelUI::Button(labels[a], { 28.0f, 20.0f }, RebelUI::Kind::Toggle, *flags[a]))
            {
                *flags[a] = !(*flags[a]);
            }

            draw->AddRectFilled({ p.x + 2.0f, p.y + 2.0f }, { p.x + 5.0f, p.y + 18.0f }, AxisColorU32(a), 1.0f);
        }
    }

    draw->PopClipRect();

    if (channels.empty())
    {
        draw->AddLine({ canvasX - 1.0f, origin.y }, { canvasX - 1.0f, canvasMax.y },
                      ImGui::GetColorU32(ctx.pal.borderSubtle));
        const char* hint = TR("Select a track to edit F-Curves.", "Selecciona una pista para editar curvas.");
        const ImVec2 ts = ImGui::CalcTextSize(hint);
        draw->AddText({ canvasMin.x + (canvasW - ts.x) * 0.5f, canvasMin.y + (canvasH - ts.y) * 0.5f },
                      ImGui::GetColorU32(ctx.pal.textMuted), hint);
        ImGui::SetCursorScreenPos(canvasMin);
        ImGui::Dummy({ canvasW, canvasH });
        return;
    }

    // Compute value range across displayed channels
    float dataMin = 0.0f;
    float dataMax = 1.0f;
    bool hasAnyKey = false;

    for (const CurveChannel& ch : channels)
    {
        for (const CurveKey& k : ch.curve->keys)
        {
            if (!hasAnyKey)
            {
                dataMin = dataMax = k.value;
                hasAnyKey = true;
            }
            else
            {
                dataMin = std::min(dataMin, k.value);
                dataMax = std::max(dataMax, k.value);
            }
        }
    }

    if (!hasAnyKey)
    {
        dataMin = -1.0f;
        dataMax = 1.0f;
    }

    const float baseSpan = std::max(0.25f, (dataMax - dataMin) * 1.35f);
    const float baseCenter = (dataMin + dataMax) * 0.5f;
    const float viewValSpan = std::clamp(baseSpan / std::max(0.05f, ctx.state.curveVerticalZoom), 0.02f, 5000.0f);
    const float viewValCenter = baseCenter + ctx.state.curveVerticalPan;
    const float valLow = viewValCenter - viewValSpan * 0.5f;
    const float valHigh = viewValCenter + viewValSpan * 0.5f;

    const float padY = 12.0f;
    const float usableH = std::max(10.0f, canvasH - padY * 2.0f);

    const auto valToY = [&](float value) -> float
    {
        const float norm = (valHigh - value) / std::max(1e-5f, valHigh - valLow);
        return canvasMin.y + padY + norm * usableH;
    };

    const auto yToVal = [&](float screenY) -> float
    {
        const float norm = (screenY - canvasMin.y - padY) / usableH;
        return valHigh - norm * (valHigh - valLow);
    };

    // Horizontal value grid lines + numeric labels on left gutter
    const int desiredHLines = std::clamp(static_cast<int>(canvasH / 34.0f), 3, 9);
    const float rawValStep = viewValSpan / static_cast<float>(desiredHLines);
    const float mag = std::pow(10.0f, std::floor(std::log10(std::max(1e-5f, rawValStep))));
    const float normStep = rawValStep / mag;
    const float niceMult = normStep <= 1.5f ? 1.0f : (normStep <= 3.5f ? 2.0f : (normStep <= 7.5f ? 5.0f : 10.0f));
    const float valStep = niceMult * mag;
    const float firstVal = std::ceil(valLow / valStep) * valStep;

    const ImU32 gridSubtle = ColorWithAlpha(ctx.pal.borderSubtle, 0.55f);
    const ImU32 zeroLineCol = ImGui::GetColorU32(ctx.pal.borderStrong);
    const ImU32 labelCol = ImGui::GetColorU32(ctx.pal.textMuted);
    const float gutterLabelTopLimit = isVec3 ? (gutterMin.y + 48.0f) : (gutterMin.y + 24.0f);

    draw->PushClipRect(origin, canvasMax, true);

    for (float v = firstVal; v <= valHigh + valStep * 0.25f; v += valStep)
    {
        const float gy = valToY(v);

        if (gy < canvasMin.y + 2.0f || gy > canvasMax.y - 2.0f)
        {
            continue;
        }

        const bool isZero = std::abs(v) < valStep * 0.05f;
        draw->AddLine({ canvasMin.x, gy }, { canvasMax.x, gy }, isZero ? zeroLineCol : gridSubtle,
                      isZero ? 1.25f : 1.0f);

        if (gy >= gutterLabelTopLimit && gy <= canvasMax.y - 8.0f)
        {
            char vBuf[24]{};
            std::snprintf(vBuf, sizeof(vBuf), "%.2f", isZero ? 0.0f : v);
            const ImVec2 ts = ImGui::CalcTextSize(vBuf);
            draw->AddText({ gutterMax.x - ts.x - 8.0f, gy - ts.y * 0.5f }, labelCol, vBuf);
        }
    }

    draw->PopClipRect();

    // Vertical time grid lines + curves + tangents + keyframes
    draw->PushClipRect(canvasMin, canvasMax, true);

    const float majorStep = ChooseMajorTickStep(ctx.state.viewDuration, canvasW, ctx.clip.fps);
    const float firstTick = std::floor(ctx.state.viewStart / majorStep) * majorStep;
    const float viewEnd = ctx.state.viewStart + ctx.state.viewDuration;

    for (float t = firstTick; t <= viewEnd + majorStep; t += majorStep)
    {
        const float gx = TimeToScreenX(t, canvasX, canvasW, ctx.state);

        if (gx >= canvasMin.x && gx <= canvasMax.x)
        {
            draw->AddLine({ gx, canvasMin.y }, { gx, canvasMax.y }, ColorWithAlpha(ctx.pal.borderSubtle, 0.38f), 1.0f);
        }
    }

    // Voice analysis reference curve when editing @voice
    if (ctx.activeTrack == "@voice" && !ctx.clip.analysis.keys.empty())
    {
        const int segs = std::clamp(static_cast<int>(canvasW / 3.0f), 64, 256);
        const ImU32 refCol = ColorWithAlpha(ctx.pal.textMuted, 0.45f);
        ImVec2 prev{};

        for (int i = 0; i <= segs; ++i)
        {
            const float t = ctx.state.viewStart + ctx.state.viewDuration * (static_cast<float>(i) / segs);
            const ImVec2 cur{ TimeToScreenX(t, canvasX, canvasW, ctx.state), valToY(ctx.clip.analysis.Sample(t)) };

            if (i > 0)
            {
                draw->AddLine(prev, cur, refCol, 1.2f);
            }

            prev = cur;
        }
    }

    // Draw sampled F-Curves
    const int samples = std::clamp(static_cast<int>(canvasW / 2.5f), 80, 320);

    for (const CurveChannel& ch : channels)
    {
        if (ch.curve->keys.empty())
        {
            continue;
        }

        const float thickness = ch.isPrimary ? 2.2f : 1.6f;
        ImVec2 prev{};

        for (int i = 0; i <= samples; ++i)
        {
            const float t = ctx.state.viewStart + ctx.state.viewDuration * (static_cast<float>(i) / samples);
            const ImVec2 cur{ TimeToScreenX(t, canvasX, canvasW, ctx.state), valToY(ch.curve->Sample(t)) };

            if (i > 0)
            {
                draw->AddLine(prev, cur, ch.color, thickness);
            }

            prev = cur;
        }
    }

    const ImVec2 mousePos = ImGui::GetMousePos();
    const bool mouseInCanvas = mousePos.x >= canvasMin.x && mousePos.x <= canvasMax.x && mousePos.y >= canvasMin.y &&
                               mousePos.y <= canvasMax.y;

    // Hit testing for tangent handles (checked first so handles take priority over keys)
    bool hitTangent = false;
    std::string hitTangentTrack;
    int hitTangentKey = -1;
    bool hitTangentOut = true;

    const float pxPerSec = std::max(1.0f, canvasW - 20.0f) / std::max(1e-4f, ctx.state.viewDuration);
    const float pxPerVal = usableH / std::max(1e-5f, valHigh - valLow);

    const auto computeHandlePos = [&](ImVec2 keyPos, float slope, bool isOut) -> ImVec2
    {
        const float dx = isOut ? 1.0f : -1.0f;
        const float dy = -slope * (pxPerVal / pxPerSec) * dx;
        const float len = std::hypot(dx, dy);
        const float scale = kTangentArmPx / std::max(1e-4f, len);
        return { keyPos.x + dx * scale, keyPos.y + dy * scale };
    };

    // Draw Bezier/Hermite tangent handles for selected keys
    const ImU32 armCol = ImGui::GetColorU32(ctx.pal.textMuted);
    const ImU32 handleFill = ImGui::GetColorU32(ctx.pal.bgCard);
    const ImU32 handleRing = ImGui::GetColorU32(ctx.pal.accent);
    const ImU32 handleHover = ImGui::GetColorU32(ctx.pal.textPrimary);

    for (const CurveChannel& ch : channels)
    {
        for (int k = 0; k < static_cast<int>(ch.curve->keys.size()); ++k)
        {
            if (!IsKeySelected(ctx.state, ch.trackName, k))
            {
                continue;
            }

            const std::size_t idx = static_cast<std::size_t>(k);
            const CurveKey& key = ch.curve->keys[idx];

            if (key.hasCustomTangent && key.tangentMode == KeyTangent::Step)
            {
                continue;
            }

            const ImVec2 kPos{ TimeToScreenX(key.time, canvasX, canvasW, ctx.state), valToY(key.value) };

            // Incoming handle (if not first key)
            if (k > 0)
            {
                const float inSlope = ResolveKeyInSlope(ch.curve->keys, idx);
                const ImVec2 hPos = computeHandlePos(kPos, inSlope, false);
                const bool hov = mouseInCanvas && std::hypot(mousePos.x - hPos.x, mousePos.y - hPos.y) <= 7.5f;

                if (hov)
                {
                    hitTangent = true;
                    hitTangentTrack = ch.trackName;
                    hitTangentKey = k;
                    hitTangentOut = false;
                }

                const bool active = ctx.state.draggingTangent && ctx.state.tangentTrack == ch.trackName &&
                                    ctx.state.tangentKeyIndex == k && !ctx.state.tangentIsOut;
                draw->AddLine(kPos, hPos, armCol, 1.25f);
                draw->AddCircleFilled(hPos, kTangentHandleRadius, handleFill, 12);
                draw->AddCircle(hPos, kTangentHandleRadius, (hov || active) ? handleHover : handleRing, 12, 1.5f);
            }

            // Outgoing handle (if not last key)
            if (k + 1 < static_cast<int>(ch.curve->keys.size()))
            {
                const float outSlope = ResolveKeyOutSlope(ch.curve->keys, idx);
                const ImVec2 hPos = computeHandlePos(kPos, outSlope, true);
                const bool hov = mouseInCanvas && std::hypot(mousePos.x - hPos.x, mousePos.y - hPos.y) <= 7.5f;

                if (hov)
                {
                    hitTangent = true;
                    hitTangentTrack = ch.trackName;
                    hitTangentKey = k;
                    hitTangentOut = true;
                }

                const bool active = ctx.state.draggingTangent && ctx.state.tangentTrack == ch.trackName &&
                                    ctx.state.tangentKeyIndex == k && ctx.state.tangentIsOut;
                draw->AddLine(kPos, hPos, armCol, 1.25f);
                draw->AddCircleFilled(hPos, kTangentHandleRadius, handleFill, 12);
                draw->AddCircle(hPos, kTangentHandleRadius, (hov || active) ? handleHover : handleRing, 12, 1.5f);
            }
        }
    }

    // Draw keyframes & collect screen positions
    struct CurveKeyScreen
    {
        std::string track;
        int keyIndex = -1;
        ImVec2 pos{ 0.0f, 0.0f };
    };

    std::vector<CurveKeyScreen> visibleKeys;
    std::string hitKeyTrack;
    int hitKeyIdx = -1;

    const ImU32 keyNormalCol = ImGui::GetColorU32(ctx.pal.textSecondary);
    const ImU32 keySelCol = ImGui::GetColorU32(ctx.pal.accent);
    const ImU32 keyHoverCol = ImGui::GetColorU32(ctx.pal.textPrimary);

    for (const CurveChannel& ch : channels)
    {
        for (int k = 0; k < static_cast<int>(ch.curve->keys.size()); ++k)
        {
            const CurveKey& key = ch.curve->keys[static_cast<std::size_t>(k)];
            const ImVec2 kPos{ TimeToScreenX(key.time, canvasX, canvasW, ctx.state), valToY(key.value) };

            if (kPos.x < canvasMin.x - 10.0f || kPos.x > canvasMax.x + 10.0f)
            {
                continue;
            }

            visibleKeys.push_back({ ch.trackName, k, kPos });

            const bool selected = IsKeySelected(ctx.state, ch.trackName, k);
            const bool hovered = !hitTangent && mouseInCanvas && std::abs(mousePos.x - kPos.x) <= 7.0f &&
                                 std::abs(mousePos.y - kPos.y) <= 7.0f;

            if (hovered)
            {
                hitKeyTrack = ch.trackName;
                hitKeyIdx = k;
            }

            const ImU32 fill = selected ? keySelCol : (hovered ? keyHoverCol : (isVec3 ? ch.color : keyNormalCol));
            const ImU32 border = selected ? keyHoverCol : ImGui::GetColorU32(ctx.pal.bgInput);
            DrawDiamond(draw, kPos, kDiamondRadius, fill, border);
        }
    }

    // Box selection overlay
    if (ctx.state.boxSelecting)
    {
        const ImVec2 bMin{ std::min(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                           std::min(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
        const ImVec2 bMax{ std::max(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                           std::max(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
        draw->AddRectFilled(bMin, bMax, ColorWithAlpha(ctx.pal.accentSoft, 0.35f));
        draw->AddRect(bMin, bMax, ImGui::GetColorU32(ctx.pal.accent), 0.0f, 0, 1.25f);
    }

    // Continuous playhead line
    const float playheadX = TimeToScreenX(ctx.cursor, canvasX, canvasW, ctx.state);

    if (playheadX >= canvasMin.x && playheadX <= canvasMax.x)
    {
        draw->AddLine({ playheadX, canvasMin.y }, { playheadX, canvasMax.y }, ImGui::GetColorU32(ctx.pal.accent), 2.0f);
    }

    draw->PopClipRect();

    // Gutter divider
    draw->AddLine({ canvasX - 1.0f, origin.y }, { canvasX - 1.0f, canvasMax.y },
                  ImGui::GetColorU32(ctx.pal.borderSubtle));

    // Canvas hitbox
    ImGui::SetCursorScreenPos(canvasMin);
    ImGui::InvisibleButton("##CurveCanvasHitbox", { canvasW, canvasH },
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);

    const bool canvasHovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();

    // Wheel zoom (horizontal; Ctrl+Wheel vertical)
    if (canvasHovered && std::abs(io.MouseWheel) > 0.001f)
    {
        if (io.KeyCtrl)
        {
            const float factor = std::pow(1.16f, io.MouseWheel);
            ctx.state.curveVerticalZoom = std::clamp(ctx.state.curveVerticalZoom * factor, 0.1f, 32.0f);
        }
        else
        {
            ZoomTimelineHorizontal(ctx, io.MouseWheel, mousePos.x, canvasX, canvasW);
        }
    }

    // MMB pan (horizontal + vertical)
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
    {
        const float dtPan = -io.MouseDelta.x / std::max(1.0f, canvasW - 20.0f) * ctx.state.viewDuration;
        const float dvPan = io.MouseDelta.y / usableH * viewValSpan;
        ctx.state.viewStart += dtPan;
        ctx.state.curveVerticalPan += dvPan;
        EnsureValidViewRange(ctx);
    }

    // LMB click: tangent handle -> key -> box-select
    if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        if (hitTangent)
        {
            ctx.onStop();
            ctx.state.draggingTangent = true;
            ctx.state.tangentTrack = hitTangentTrack;
            ctx.state.tangentKeyIndex = hitTangentKey;
            ctx.state.tangentIsOut = hitTangentOut;

            if (AnimationCurve* curve = ResolveCurve(ctx.clip, hitTangentTrack);
                curve && hitTangentKey >= 0 && hitTangentKey < static_cast<int>(curve->keys.size()))
            {
                const std::size_t idx = static_cast<std::size_t>(hitTangentKey);
                CurveKey& key = curve->keys[idx];

                if (!key.hasCustomTangent || key.tangentMode != KeyTangent::Free)
                {
                    key.inTangent = ResolveKeyInSlope(curve->keys, idx);
                    key.outTangent = ResolveKeyOutSlope(curve->keys, idx);
                    key.tangentMode = KeyTangent::Free;
                    key.hasCustomTangent = true;
                    ctx.onMark();
                }
            }
        }
        else if (hitKeyIdx >= 0)
        {
            ctx.onStop();

            if (io.KeyShift)
            {
                ToggleKeySelection(ctx, hitKeyTrack, hitKeyIdx);
            }
            else if (!IsKeySelected(ctx.state, hitKeyTrack, hitKeyIdx))
            {
                SelectSingleKey(ctx, hitKeyTrack, hitKeyIdx);
            }

            const float anchorT = ScreenXToTime(mousePos.x, canvasX, canvasW, ctx.state);
            const float anchorV = yToVal(mousePos.y);
            BeginKeyDrag(ctx, anchorT, anchorV, true);
        }
        else
        {
            if (!io.KeyShift)
            {
                ctx.state.selection.clear();
                ctx.selectedKey = -1;
            }

            ctx.state.boxSelecting = true;
            ctx.state.boxStart = mousePos;
            ctx.state.boxEnd = mousePos;
        }
    }

    // Active tangent handle drag
    if (ctx.state.draggingTangent && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        if (AnimationCurve* curve = ResolveCurve(ctx.clip, ctx.state.tangentTrack);
            curve && ctx.state.tangentKeyIndex >= 0 &&
            ctx.state.tangentKeyIndex < static_cast<int>(curve->keys.size()))
        {
            CurveKey& key = curve->keys[static_cast<std::size_t>(ctx.state.tangentKeyIndex)];
            const float mt = ScreenXToTime(mousePos.x, canvasX, canvasW, ctx.state);
            const float mv = yToVal(mousePos.y);
            const float minDt = std::max(0.01f * ctx.state.viewDuration, 1e-3f);

            if (ctx.state.tangentIsOut)
            {
                const float dt = mt - key.time;

                if (dt >= minDt)
                {
                    const float slope = std::clamp((mv - key.value) / dt, -500.0f, 500.0f);
                    key.outTangent = slope;

                    if (!io.KeyAlt)
                    {
                        key.inTangent = slope;
                    }

                    key.tangentMode = KeyTangent::Free;
                    key.hasCustomTangent = true;
                    ctx.onMark();
                }
            }
            else
            {
                const float dt = key.time - mt;

                if (dt >= minDt)
                {
                    const float slope = std::clamp((key.value - mv) / dt, -500.0f, 500.0f);
                    key.inTangent = slope;

                    if (!io.KeyAlt)
                    {
                        key.outTangent = slope;
                    }

                    key.tangentMode = KeyTangent::Free;
                    key.hasCustomTangent = true;
                    ctx.onMark();
                }
            }
        }
    }
    else if (ctx.state.draggingKeys && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        const float curT = ScreenXToTime(mousePos.x, canvasX, canvasW, ctx.state);
        const float curV = yToVal(mousePos.y);
        UpdateKeyDrag(ctx, curT, curV, io.KeyCtrl);
    }
    else if (ctx.state.boxSelecting)
    {
        ctx.state.boxEnd = mousePos;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            const ImVec2 bMin{ std::min(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                               std::min(ctx.state.boxStart.y, ctx.state.boxEnd.y) };
            const ImVec2 bMax{ std::max(ctx.state.boxStart.x, ctx.state.boxEnd.x),
                               std::max(ctx.state.boxStart.y, ctx.state.boxEnd.y) };

            for (const CurveKeyScreen& sk : visibleKeys)
            {
                if (sk.pos.x >= bMin.x && sk.pos.x <= bMax.x && sk.pos.y >= bMin.y && sk.pos.y <= bMax.y)
                {
                    SelectedKeyRef ref{ sk.track, sk.keyIndex };

                    if (std::find(ctx.state.selection.begin(), ctx.state.selection.end(), ref) ==
                        ctx.state.selection.end())
                    {
                        ctx.state.selection.push_back(ref);
                    }
                }
            }

            SyncPrimarySelection(ctx);
            ctx.state.boxSelecting = false;
        }
    }

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        ctx.state.draggingTangent = false;
        ctx.state.draggingKeys = false;
        ctx.state.draggingCurveValues = false;
        ctx.state.dragSnapshots.clear();
    }

    if (hitTangent && canvasHovered)
    {
        ImGui::SetTooltip("%s", TR("Drag tangent (Hold Alt to break)", "Arrastra tangente (Alt para separar)"));
    }
    else if (hitKeyIdx >= 0 && canvasHovered)
    {
        if (const AnimationCurve* curve = ResolveCurve(ctx.clip, hitKeyTrack))
        {
            const CurveKey& k = curve->keys[static_cast<std::size_t>(hitKeyIdx)];
            ImGui::SetTooltip("%s\n%.3f s  |  %.3f", hitKeyTrack.c_str(), k.time, k.value);
        }
    }
}

} // namespace

void ResetTimelineUi(const AnimationPanel* panel)
{
    if (panel)
    {
        gTimelineStates.erase(panel);
    }
}

void AnimationPanel::DrawTimeline(Editor& editor, const SkinnedModelAsset&)
{
    if (editingGraph)
    {
        return;
    }

    const auto pal = ZealUI::BuildPalette();
    TimelineState& state = gTimelineStates[this];

    TimelineContext ctx{
        document.clip,
        document.rig,
        cursor,
        zoom,
        track,
        selectedKey,
        selectedControl,
        playing,
        loop,
        state,
        pal,
        [&]() { Mark(); },
        [&]() { PushUndoSnapshot(); },
        [&]()
        {
            if (playing)
            {
                Stop(editor);
            }
            else
            {
                if (cursor >= document.clip.duration)
                {
                    cursor = 0.0f;
                }

                playing = true;

                if (!document.clip.voice.empty() &&
                    !editor.audioEngine.PreviewDialogue(editor.assets.Path(document.clip.voice), cursor))
                {
                    notice = TR("Voice unavailable. Playing silently.", "Voz no disponible. Reproducción sin sonido.");
                }
            }
        },
        [&]() { Stop(editor); },
        [&](const std::string& path) { SelectTrack(path); }
    };

    PruneSelection(ctx);
    EnsureValidViewRange(ctx);

    const bool timelineHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const bool timelineFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    HandleTimelineShortcuts(ctx, timelineHovered || timelineFocused, editor.animationFocused);

    DrawTimelineHeader(ctx);
    ImGui::Spacing();

    const ImVec2 rulerOrigin = ImGui::GetCursorScreenPos();
    const float totalW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
    DrawTimeRuler(ctx, rulerOrigin, totalW);
    ImGui::SetCursorScreenPos({ rulerOrigin.x, rulerOrigin.y + kRulerHeight });

    DrawEventPopupOrInlineInspector(ctx);

    const ImVec2 bodyOrigin = ImGui::GetCursorScreenPos();
    const ImVec2 bodyAvail = ImGui::GetContentRegionAvail();
    const ImVec2 bodySize{ std::max(120.0f, bodyAvail.x), std::max(48.0f, bodyAvail.y) };

    if (state.viewMode == TimelineViewMode::DopeSheet)
    {
        DrawDopeSheet(ctx, bodyOrigin, bodySize);
    }
    else
    {
        DrawCurveCanvas(ctx, bodyOrigin, bodySize);
    }
}
