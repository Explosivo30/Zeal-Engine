#include "AnimationPanel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <unordered_map>

using namespace AnimationWidgets;

namespace
{

constexpr int kAnyStateNodeId = -1;
constexpr float kNodeWidth = 148.0f;
constexpr float kNodeHeight = 46.0f;

struct GraphEditorState
{
    ImVec2 pan{ 24.0f, 24.0f };
    float zoom = 1.0f;
    ImVec2 anyStatePos{ -190.0f, 20.0f };
    bool needsAutoFrame = true;
    int selectedTransition = -1;
    int selectedBlendSample = 0;

    bool connecting = false;
    int connectFromNode = -2; // -1 = Any State, >= 0 = state index
    bool connectFromContextMenu = false;
    ImVec2 connectStartMouse{ 0.0f, 0.0f };
    bool connectDraggedAway = false;

    int draggingNode = -2;
    bool dragUndoPushed = false;
    bool dragMoved = false;

    bool panning = false;

    int renamingNode = -2;
    bool renameFocusPending = false;
    char renameBuf[192]{};

    ImVec2 contextClickWorld{ 0.0f, 0.0f };
    int contextNodeId = -2;
    int contextTransitionIdx = -1;

    std::string boneFilter;
};

GraphEditorState& GraphUiFor(const AnimationPanel* panel)
{
    static std::unordered_map<const AnimationPanel*, GraphEditorState> states;
    return states[panel];
}

std::string TrimWhitespace(const std::string& text)
{
    size_t start = 0;

    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])))
    {
        ++start;
    }

    size_t end = text.size();

    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
    {
        --end;
    }

    return text.substr(start, end - start);
}

std::string MakeUniqueName(const std::string& base, const std::vector<std::string>& existing)
{
    auto exists = [&](const std::string& candidate) -> bool
    {
        return std::find(existing.begin(), existing.end(), candidate) != existing.end();
    };

    if (!exists(base))
    {
        return base;
    }

    for (int suffix = 2; suffix < 10000; ++suffix)
    {
        const std::string candidate = base + " " + std::to_string(suffix);

        if (!exists(candidate))
        {
            return candidate;
        }
    }

    return base + "_new";
}

bool EditNameCommitted(const char* label, std::string& value, const std::vector<std::string>& existing,
                       bool requireUnique)
{
    struct EditState
    {
        std::string draft;
        bool wasActive = false;
    };

    static std::unordered_map<ImGuiID, EditState> editStates;
    const ImGuiID id = ImGui::GetID(label);
    EditState& state = editStates[id];

    if (!state.wasActive)
    {
        state.draft = value;
    }

    char buffer[192]{};
    std::snprintf(buffer, sizeof(buffer), "%s", state.draft.c_str());

    const bool enterPressed = ImGui::InputText(
        label, buffer, sizeof(buffer),
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivatedAfterEdit();
    state.wasActive = active;

    if (active || enterPressed || deactivated)
    {
        state.draft = buffer;
    }

    if (enterPressed || deactivated)
    {
        const std::string trimmed = TrimWhitespace(state.draft);

        if (trimmed.empty() || trimmed == value)
        {
            state.draft = value;
            return false;
        }

        if (requireUnique && std::find(existing.begin(), existing.end(), trimmed) != existing.end())
        {
            state.draft = value;
            return false;
        }

        value = trimmed;
        state.draft = value;
        return true;
    }

    return false;
}

ImVec2 EvalCubicBezier(const ImVec2& p0, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, float t)
{
    const float u = 1.0f - t;
    const float tt = t * t;
    const float uu = u * u;
    const float uuu = uu * u;
    const float ttt = tt * t;

    return {
        uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x,
        uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y
    };
}

ImVec2 EvalCubicBezierTangent(const ImVec2& p0, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, float t)
{
    const float u = 1.0f - t;
    return {
        3.0f * u * u * (p1.x - p0.x) + 6.0f * u * t * (p2.x - p1.x) + 3.0f * t * t * (p3.x - p2.x),
        3.0f * u * u * (p1.y - p0.y) + 6.0f * u * t * (p2.y - p1.y) + 3.0f * t * t * (p3.y - p2.y)
    };
}

float DistPointToSegmentSq(const ImVec2& p, const ImVec2& a, const ImVec2& b)
{
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float apx = p.x - a.x;
    const float apy = p.y - a.y;
    const float abLenSq = abx * abx + aby * aby;
    const float t = (abLenSq > 1e-6f) ? std::clamp((apx * abx + apy * aby) / abLenSq, 0.0f, 1.0f) : 0.0f;
    const float cx = a.x + abx * t;
    const float cy = a.y + aby * t;
    const float dx = p.x - cx;
    const float dy = p.y - cy;
    return dx * dx + dy * dy;
}

float DistanceToCubicBezier(const ImVec2& pt, const ImVec2& p0, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3)
{
    constexpr int kSamples = 20;
    float bestSq = 1e18f;
    ImVec2 prev = p0;

    for (int s = 1; s <= kSamples; ++s)
    {
        const float t = static_cast<float>(s) / static_cast<float>(kSamples);
        const ImVec2 curr = EvalCubicBezier(p0, p1, p2, p3, t);
        bestSq = std::min(bestSq, DistPointToSegmentSq(pt, prev, curr));
        prev = curr;
    }

    return std::sqrt(bestSq);
}

struct EdgeAnchor
{
    ImVec2 point;
    ImVec2 normal;
};

EdgeAnchor IntersectRectEdge(const ImVec2& rMin, const ImVec2& rMax, const ImVec2& target)
{
    const ImVec2 center{ (rMin.x + rMax.x) * 0.5f, (rMin.y + rMax.y) * 0.5f };
    const float halfW = std::max(1.0f, (rMax.x - rMin.x) * 0.5f);
    const float halfH = std::max(1.0f, (rMax.y - rMin.y) * 0.5f);
    const float dx = target.x - center.x;
    const float dy = target.y - center.y;

    if (std::fabs(dx) < 1e-4f && std::fabs(dy) < 1e-4f)
    {
        return { { rMax.x, center.y }, { 1.0f, 0.0f } };
    }

    const float tx = (std::fabs(dx) > 1e-4f) ? (halfW / std::fabs(dx)) : 1e9f;
    const float ty = (std::fabs(dy) > 1e-4f) ? (halfH / std::fabs(dy)) : 1e9f;

    if (tx < ty)
    {
        const float sx = (dx >= 0.0f) ? 1.0f : -1.0f;
        return {
            { center.x + sx * halfW, center.y + dy * tx },
            { sx, 0.0f }
        };
    }

    const float sy = (dy >= 0.0f) ? 1.0f : -1.0f;
    return {
        { center.x + dx * ty, center.y + sy * halfH },
        { 0.0f, sy }
    };
}

ImVec2 ShiftPointOnRectEdge(const ImVec2& rMin, const ImVec2& rMax, const EdgeAnchor& anchor,
                            const ImVec2& perp, float shift)
{
    const float marginX = std::min(8.0f, (rMax.x - rMin.x) * 0.2f);
    const float marginY = std::min(8.0f, (rMax.y - rMin.y) * 0.2f);

    if (std::fabs(anchor.normal.x) > 0.5f)
    {
        const float y = std::clamp(anchor.point.y + perp.y * shift, rMin.y + marginY, rMax.y - marginY);
        return { anchor.point.x, y };
    }

    const float x = std::clamp(anchor.point.x + perp.x * shift, rMin.x + marginX, rMax.x - marginX);
    return { x, anchor.point.y };
}

std::string ToLowerAscii(const std::string& text)
{
    std::string out = text;

    for (char& ch : out)
    {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }

    return out;
}

bool MatchesAnyKeyword(const std::string& lowerName, std::initializer_list<const char*> keywords)
{
    for (const char* kw : keywords)
    {
        if (lowerName.find(kw) != std::string::npos)
        {
            return true;
        }
    }

    return false;
}

std::vector<std::string> CollectStateNames(const GraphLayer& layer)
{
    std::vector<std::string> names;
    names.reserve(layer.states.size());

    for (const GraphState& st : layer.states)
    {
        names.push_back(st.name);
    }

    return names;
}

std::vector<std::string> CollectLayerNames(const AnimationDocument& document)
{
    std::vector<std::string> names;
    names.reserve(document.layers.size());

    for (const GraphLayer& layer : document.layers)
    {
        names.push_back(layer.name);
    }

    return names;
}

std::vector<std::string> CollectParameterNames(const AnimationDocument& document)
{
    std::vector<std::string> names;
    names.reserve(document.parameters.size());

    for (const GraphParameter& param : document.parameters)
    {
        names.push_back(param.name);
    }

    return names;
}

std::vector<std::string> CollectClipChoices(AssetManager& assets, const SkinnedModelAsset& asset)
{
    std::vector<std::string> clips;

    for (const AnimationClipAsset& source : asset.clips)
    {
        clips.push_back(source.name);
    }

    for (const AssetEntry& entry : assets.Entries())
    {
        if (entry.kind == AssetKind::Clip)
        {
            clips.push_back(entry.key);
        }
    }

    return clips;
}

std::string ResolveClipGuid(AssetManager& assets, const std::string& value)
{
    for (const AssetEntry& entry : assets.Entries())
    {
        if (entry.kind == AssetKind::Clip && entry.key == value && !entry.guid.empty())
        {
            return entry.guid;
        }
    }

    return value;
}

std::string TransitionSummary(const GraphTransition& link)
{
    auto opLabel = [](int comp) -> const char*
    {
        switch (comp)
        {
        case 0: return ">";
        case 1: return "<";
        case 2: return "=";
        default: return "End";
        }
    };

    if (!link.conditions.empty())
    {
        const GraphCondition& c = link.conditions.front();
        char buf[96]{};

        if (c.comparison == 3)
        {
            std::snprintf(buf, sizeof(buf), "End");
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "%s %s %.2f",
                          c.parameter.empty() ? "?" : c.parameter.c_str(),
                          opLabel(c.comparison), c.threshold);
        }

        if (link.conditions.size() > 1)
        {
            return std::string(buf) + " (+" + std::to_string(link.conditions.size() - 1) + ")";
        }

        return buf;
    }

    if (link.comparison == 3)
    {
        return link.hasExitTime ? "Exit" : "At end";
    }

    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "%s %s %.2f",
                  link.parameter.empty() ? "?" : link.parameter.c_str(),
                  opLabel(link.comparison), link.threshold);
    return buf;
}

void SyncLegacyTransitionFields(GraphTransition& link)
{
    if (!link.conditions.empty())
    {
        link.parameter = link.conditions.front().parameter;
        link.comparison = link.conditions.front().comparison;
        link.threshold = link.conditions.front().threshold;
    }
    else
    {
        link.parameter.clear();
        link.comparison = 3;
        link.threshold = 0.0f;
    }
}

void FrameAllNodes(const GraphLayer& layer, GraphEditorState& ui, const ImVec2& canvasSize)
{
    float minX = ui.anyStatePos.x;
    float minY = ui.anyStatePos.y;
    float maxX = ui.anyStatePos.x + kNodeWidth;
    float maxY = ui.anyStatePos.y + kNodeHeight;

    for (const GraphState& st : layer.states)
    {
        minX = std::min(minX, st.x);
        minY = std::min(minY, st.y);
        maxX = std::max(maxX, st.x + kNodeWidth);
        maxY = std::max(maxY, st.y + kNodeHeight);
    }

    const float pad = 56.0f;
    const float bboxW = std::max(120.0f, (maxX - minX) + pad * 2.0f);
    const float bboxH = std::max(80.0f, (maxY - minY) + pad * 2.0f);

    ui.zoom = std::clamp(std::min(canvasSize.x / bboxW, canvasSize.y / bboxH), 0.5f, 1.25f);
    const float centerX = (minX + maxX) * 0.5f;
    const float centerY = (minY + maxY) * 0.5f;
    ui.pan.x = canvasSize.x * 0.5f - centerX * ui.zoom;
    ui.pan.y = canvasSize.y * 0.5f - centerY * ui.zoom;
    ui.needsAutoFrame = false;
}

void BeginInlineRename(const GraphLayer& layer, int stateIndex, GraphEditorState& ui)
{
    if (stateIndex < 0 || stateIndex >= static_cast<int>(layer.states.size()))
    {
        return;
    }

    ui.renamingNode = stateIndex;
    ui.renameFocusPending = true;
    std::snprintf(ui.renameBuf, sizeof(ui.renameBuf), "%s", layer.states[stateIndex].name.c_str());
}

bool DeleteStateAt(GraphLayer& layer, int stateIndex, int& selectedState, GraphEditorState& ui,
                   std::string& notice, const std::function<void()>& pushUndo,
                   const std::function<void()>& markDirty)
{
    if (layer.states.size() <= 1)
    {
        notice = TR("Cannot delete the last state in a layer.",
                    "No se puede eliminar el último estado de una capa.");
        return false;
    }

    if (stateIndex < 0 || stateIndex >= static_cast<int>(layer.states.size()))
    {
        return false;
    }

    pushUndo();
    layer.states.erase(layer.states.begin() + stateIndex);
    layer.transitions.erase(
        std::remove_if(layer.transitions.begin(), layer.transitions.end(),
                       [&](const GraphTransition& link)
                       {
                           const bool fromDeleted = (link.fromState != "*" && link.from == stateIndex);
                           return fromDeleted || link.to == stateIndex;
                       }),
        layer.transitions.end());

    for (GraphTransition& link : layer.transitions)
    {
        if (link.fromState != "*" && link.from > stateIndex)
        {
            --link.from;
        }

        if (link.to > stateIndex)
        {
            --link.to;
        }
    }

    selectedState = std::clamp(selectedState, 0, static_cast<int>(layer.states.size()) - 1);
    ui.selectedTransition = -1;
    ui.draggingNode = -2;
    ui.dragUndoPushed = false;
    ui.dragMoved = false;
    ui.connecting = false;
    ui.connectFromNode = -2;
    ui.connectFromContextMenu = false;
    ui.renamingNode = -2;
    markDirty();
    return true;
}

bool DeleteTransitionAt(GraphLayer& layer, int transIndex, GraphEditorState& ui,
                        const std::function<void()>& pushUndo, const std::function<void()>& markDirty)
{
    if (transIndex < 0 || transIndex >= static_cast<int>(layer.transitions.size()))
    {
        return false;
    }

    pushUndo();
    layer.transitions.erase(layer.transitions.begin() + transIndex);

    if (ui.selectedTransition == transIndex)
    {
        ui.selectedTransition = -1;
    }
    else if (ui.selectedTransition > transIndex)
    {
        --ui.selectedTransition;
    }

    markDirty();
    return true;
}

bool DuplicateStateAt(GraphLayer& layer, int stateIndex, int& selectedState, GraphEditorState& ui,
                      const std::function<void()>& pushUndo, const std::function<void()>& markDirty)
{
    if (stateIndex < 0 || stateIndex >= static_cast<int>(layer.states.size()))
    {
        return false;
    }

    const std::vector<std::string> existing = CollectStateNames(layer);
    pushUndo();

    GraphState copy = layer.states[stateIndex];
    copy.name = MakeUniqueName(copy.name, existing);
    copy.x += 36.0f;
    copy.y += 36.0f;
    layer.states.push_back(copy);
    selectedState = static_cast<int>(layer.states.size()) - 1;
    ui.selectedTransition = -1;
    markDirty();
    return true;
}

bool SetAsEntryState(GraphLayer& layer, int stateIndex, int& selectedState, GraphEditorState& ui,
                     const std::function<void()>& pushUndo, const std::function<void()>& markDirty)
{
    if (stateIndex <= 0 || stateIndex >= static_cast<int>(layer.states.size()))
    {
        return false;
    }

    pushUndo();
    const GraphState entry = layer.states[stateIndex];
    layer.states.erase(layer.states.begin() + stateIndex);
    layer.states.insert(layer.states.begin(), entry);

    auto remapIndex = [&](int idx) -> int
    {
        if (idx == stateIndex)
        {
            return 0;
        }

        if (idx >= 0 && idx < stateIndex)
        {
            return idx + 1;
        }

        return idx;
    };

    for (GraphTransition& link : layer.transitions)
    {
        if (link.fromState != "*")
        {
            link.from = remapIndex(link.from);
        }

        link.to = remapIndex(link.to);
    }

    selectedState = 0;
    ui.renamingNode = -2;
    markDirty();
    return true;
}

void DrawGraphToolbar(AnimationDocument& document, int& selectedLayer, int& selectedState,
                      GraphEditorState& ui, const std::function<void()>& pushUndo,
                      const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();
    const float btnH = 26.0f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgToolbar);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.borderSubtle);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 8.0f, 4.0f });
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 6.0f, 4.0f });
    ImGui::BeginChild("##GraphTopBar", { 0.0f, 36.0f }, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (RebelUI::Button(TR("State", "Estado"), { 0.0f, btnH }, RebelUI::Kind::Primary, false, RebelUI::Icon::Plus))
    {
        GraphLayer& layer = document.layers[selectedLayer];
        const std::vector<std::string> existing = CollectStateNames(layer);
        pushUndo();
        GraphState next;
        next.name = MakeUniqueName("State", existing);
        next.x = 220.0f + 190.0f * static_cast<float>(layer.states.size() % 3);
        next.y = 40.0f + 92.0f * static_cast<float>(layer.states.size() / 3);
        selectedState = static_cast<int>(layer.states.size());
        ui.selectedTransition = -1;
        layer.states.push_back(next);
        markDirty();
    }

    ImGui::SameLine();

    if (RebelUI::Button(TR("Layer", "Capa"), { 0.0f, btnH }, RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus))
    {
        const std::vector<std::string> existing = CollectLayerNames(document);
        pushUndo();
        GraphLayer extra;
        extra.name = MakeUniqueName("Layer", existing);
        extra.states.push_back({ "Empty", "" });
        document.layers.push_back(extra);
        selectedLayer = static_cast<int>(document.layers.size()) - 1;
        selectedState = 0;
        ui.selectedTransition = -1;
        ui.needsAutoFrame = true;
        markDirty();
    }

    ImGui::SameLine();

    if (RebelUI::Button(TR("Parameter", "Parámetro"), { 0.0f, btnH }, RebelUI::Kind::Secondary, false,
                        RebelUI::Icon::Plus))
    {
        const std::vector<std::string> existing = CollectParameterNames(document);
        pushUndo();
        document.parameters.push_back({ MakeUniqueName("Param", existing), 0, 0.0f });
        markDirty();
    }

    ImGui::SameLine();
    ImGui::SetNextItemWidth(135.0f);

    if (ImGui::BeginCombo("##GraphLayerSelect", document.layers[selectedLayer].name.c_str()))
    {
        for (int i = 0; i < static_cast<int>(document.layers.size()); ++i)
        {
            if (ImGui::Selectable(document.layers[i].name.c_str(), i == selectedLayer))
            {
                selectedLayer = i;
                selectedState = 0;
                ui.selectedTransition = -1;
                ui.needsAutoFrame = true;
            }
        }

        ImGui::EndCombo();
    }

    ImGui::SameLine();

    if (RebelUI::Button(TR("Frame", "Encuadrar"), { 0.0f, btnH }, RebelUI::Kind::Utility, false,
                        RebelUI::Icon::Refresh))
    {
        ui.needsAutoFrame = true;
    }

    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(pal.textMuted, "%.0f%%", ui.zoom * 100.0f);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void DrawBoneMaskTree(GraphLayer& layer, const SkinnedModelAsset& asset, GraphEditorState& ui,
                      const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();
    const auto& bones = asset.skeleton.bones;

    auto isMasked = [&](const std::string& name) -> bool
    {
        return std::find(layer.mask.begin(), layer.mask.end(), name) != layer.mask.end();
    };

    auto setBoneMask = [&](const std::string& name, bool enabled)
    {
        auto it = std::find(layer.mask.begin(), layer.mask.end(), name);

        if (enabled && it == layer.mask.end())
        {
            layer.mask.push_back(name);
        }
        else if (!enabled && it != layer.mask.end())
        {
            layer.mask.erase(it);
        }
    };

    std::vector<std::vector<int>> children(bones.size());
    std::vector<int> roots;

    for (int i = 0; i < static_cast<int>(bones.size()); ++i)
    {
        const int parent = bones[i].parentIndex;

        if (parent >= 0 && parent < static_cast<int>(bones.size()))
        {
            children[parent].push_back(i);
        }
        else
        {
            roots.push_back(i);
        }
    }

    std::function<void(int, bool)> setBranch = [&](int boneIdx, bool enabled)
    {
        setBoneMask(bones[boneIdx].name, enabled);

        for (int child : children[boneIdx])
        {
            setBranch(child, enabled);
        }
    };

    if (RebelUI::BeginComponentCard("BoneMaskTree", TR("Bone Mask", "Máscara de huesos"),
                                    RebelUI::Icon::Characters, nullptr, false).open)
    {
        ImGui::TextColored(pal.textMuted, "%s",
                           TR("Empty selects the whole body unless Face is active.",
                              "Vacía incluye el cuerpo entero salvo si activas Cara."));

        // One-click presets
        if (RebelUI::SmallButton(TR("All", "Todos")))
        {
            layer.mask.clear();

            for (const Bone& b : bones)
            {
                layer.mask.push_back(b.name);
            }

            markDirty();
        }

        ImGui::SameLine();

        if (RebelUI::SmallButton(TR("None", "Ninguno")))
        {
            layer.mask.clear();
            markDirty();
        }

        ImGui::SameLine();

        if (RebelUI::SmallButton(TR("Upper", "Superior")))
        {
            layer.mask.clear();

            for (const Bone& b : bones)
            {
                const std::string low = ToLowerAscii(b.name);

                if (MatchesAnyKeyword(low, { "spine", "chest", "torso", "neck", "head", "shoulder",
                                             "clavicle", "arm", "forearm", "elbow", "wrist", "hand",
                                             "finger", "thumb", "index", "middle", "ring", "pinky" }))
                {
                    layer.mask.push_back(b.name);
                }
            }

            markDirty();
        }

        ImGui::SameLine();

        if (RebelUI::SmallButton(TR("Lower", "Inferior")))
        {
            layer.mask.clear();

            for (const Bone& b : bones)
            {
                const std::string low = ToLowerAscii(b.name);

                if (MatchesAnyKeyword(low, { "hip", "pelvis", "root", "thigh", "upleg", "leg",
                                             "knee", "calf", "shin", "ankle", "foot", "toe" }))
                {
                    layer.mask.push_back(b.name);
                }
            }

            markDirty();
        }

        ImGui::SameLine();

        if (RebelUI::SmallButton(TR("Face", "Cara")))
        {
            layer.mask.clear();

            for (const Bone& b : bones)
            {
                const std::string low = ToLowerAscii(b.name);

                if (MatchesAnyKeyword(low, { "head", "neck", "jaw", "face", "eye", "brow", "lip", "mouth", "cheek" }))
                {
                    layer.mask.push_back(b.name);
                }
            }

            markDirty();
        }

        EditName(TR("Search bones", "Buscar huesos"), ui.boneFilter);

        ImGui::BeginChild("##BoneTreeScroll", { 0.0f, 165.0f }, ImGuiChildFlags_Borders);

        std::function<bool(int)> branchMatchesFilter = [&](int boneIdx) -> bool
        {
            if (ui.boneFilter.empty() || ContainsCaseInsensitive(bones[boneIdx].name, ui.boneFilter))
            {
                return true;
            }

            for (int child : children[boneIdx])
            {
                if (branchMatchesFilter(child))
                {
                    return true;
                }
            }

            return false;
        };

        std::function<void(int)> drawBoneNode = [&](int boneIdx)
        {
            if (!branchMatchesFilter(boneIdx))
            {
                return;
            }

            const Bone& bone = bones[boneIdx];
            const bool hasChildren = !children[boneIdx].empty();
            bool enabled = isMasked(bone.name);

            ImGui::PushID(boneIdx);

            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;

            if (!hasChildren)
            {
                flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
            }
            else if (!ui.boneFilter.empty())
            {
                flags |= ImGuiTreeNodeFlags_DefaultOpen;
            }

            if (ImGui::Checkbox("##MaskCheck", &enabled))
            {
                if (ImGui::GetIO().KeyShift)
                {
                    setBranch(boneIdx, enabled);
                }
                else
                {
                    setBoneMask(bone.name, enabled);
                }

                markDirty();
            }

            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            {
                ImGui::SetTooltip("%s", TR("Shift+click to toggle branch", "Shift+clic para incluir hijos"));
            }

            ImGui::SameLine();

            const bool opened = ImGui::TreeNodeEx("##BoneBranch", flags, "%s", bone.name.c_str());

            if (hasChildren)
            {
                ImGui::SameLine();

                if (RebelUI::SmallButton(enabled ? TR("-Sub", "-Rama") : TR("+Sub", "+Rama")))
                {
                    setBranch(boneIdx, !enabled);
                    markDirty();
                }
            }

            if (opened && hasChildren)
            {
                for (int child : children[boneIdx])
                {
                    drawBoneNode(child);
                }

                ImGui::TreePop();
            }

            ImGui::PopID();
        };

        for (int rootIdx : roots)
        {
            drawBoneNode(rootIdx);
        }

        ImGui::EndChild();
        RebelUI::EndComponentCard();
    }
}

void DrawLayerInspector(AnimationDocument& document, AnimationPlayback& playback, bool graphReady,
                        int& selectedLayer, int& selectedState, std::string& notice,
                        const SkinnedModelAsset& asset, GraphEditorState& ui,
                        const std::function<void()>& pushUndo, const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();

    // Parameters card
    if (RebelUI::BeginComponentCard("GraphParameters", TR("Parameters", "Parámetros"),
                                    RebelUI::Icon::Settings, nullptr, true).open)
    {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;

        for (int i = 0; i < static_cast<int>(document.parameters.size()); ++i)
        {
            GraphParameter& param = document.parameters[i];
            ImGui::PushID(300 + i);
            const std::string before = param.name;
            const std::vector<std::string> existingParams = CollectParameterNames(document);

            const float availW = ImGui::GetContentRegionAvail().x;
            const float trashW = 24.0f;
            const float typeW = 78.0f;
            const float valW = graphReady ? (param.type == 1 ? 36.0f : (param.type == 2 ? 44.0f : 48.0f)) : 0.0f;
            const int gaps = graphReady ? 3 : 2;
            const float nameW = std::max(48.0f, availW - typeW - valW - trashW - spacing * static_cast<float>(gaps));

            ImGui::SetNextItemWidth(nameW);

            if (EditNameCommitted("##ParamName", param.name, existingParams, true))
            {
                if (playback.values.count(before))
                {
                    playback.values[param.name] = playback.values[before];
                    playback.values.erase(before);
                }

                for (GraphLayer& layer : document.layers)
                {
                    for (GraphTransition& link : layer.transitions)
                    {
                        if (link.parameter == before)
                        {
                            link.parameter = param.name;
                        }

                        for (GraphCondition& cond : link.conditions)
                        {
                            if (cond.parameter == before)
                            {
                                cond.parameter = param.name;
                            }
                        }
                    }

                    for (GraphState& st : layer.states)
                    {
                        if (st.speedParameter == before)
                        {
                            st.speedParameter = param.name;
                        }

                        if (st.blendSpace1D.parameter == before)
                        {
                            st.blendSpace1D.parameter = param.name;
                        }

                        if (st.blendSpace2D.parameterX == before)
                        {
                            st.blendSpace2D.parameterX = param.name;
                        }

                        if (st.blendSpace2D.parameterY == before)
                        {
                            st.blendSpace2D.parameterY = param.name;
                        }
                    }
                }

                markDirty();
            }

            ImGui::SameLine();
            ImGui::SetNextItemWidth(typeW);

            if (ImGui::Combo("##ParamType", &param.type, "Float\0Bool\0Trigger\0"))
            {
                markDirty();
            }

            if (graphReady)
            {
                ImGui::SameLine();
                float& value = playback.values[param.name];

                if (param.type == 0)
                {
                    ImGui::SetNextItemWidth(valW);
                    ImGui::DragFloat("##ParamVal", &value, 0.02f);
                }
                else if (param.type == 1)
                {
                    bool active = value > 0.0f;

                    if (RebelUI::ToggleSwitch("##ParamBool", &active))
                    {
                        value = active ? 1.0f : 0.0f;
                    }
                }
                else if (RebelUI::Button(TR("Fire", "Act."), { valW, 22.0f }, RebelUI::Kind::Secondary))
                {
                    value = 1.0f;
                }
            }

            ImGui::SameLine();
            const bool removeParam = RebelUI::IconButton("##RemoveParam", RebelUI::Icon::Trash,
                                                         TR("Remove unused parameter", "Quitar parámetro sin usar"),
                                                         { 22.0f, 22.0f }, RebelUI::Kind::Destructive);
            ImGui::PopID();

            if (removeParam)
            {
                bool used = false;

                for (const GraphLayer& layer : document.layers)
                {
                    for (const GraphTransition& link : layer.transitions)
                    {
                        if (link.comparison != 3 && link.parameter == param.name)
                        {
                            used = true;
                        }

                        for (const GraphCondition& cond : link.conditions)
                        {
                            if (cond.comparison != 3 && cond.parameter == param.name)
                            {
                                used = true;
                            }
                        }
                    }

                    for (const GraphState& st : layer.states)
                    {
                        if (st.speedParameter == param.name ||
                            st.blendSpace1D.parameter == param.name ||
                            st.blendSpace2D.parameterX == param.name ||
                            st.blendSpace2D.parameterY == param.name)
                        {
                            used = true;
                        }
                    }
                }

                if (used)
                {
                    notice = TR("Remove references to this parameter (transitions, speed, or blend space) first.",
                                "Quita primero las referencias a este parámetro (transiciones, velocidad o blend space).");
                }
                else
                {
                    pushUndo();
                    document.parameters.erase(document.parameters.begin() + i);
                    markDirty();
                    break;
                }
            }
        }

        if (document.parameters.empty())
        {
            ImGui::TextColored(pal.textMuted, "%s", TR("No parameters yet.", "Sin parámetros todavía."));
        }

        RebelUI::EndComponentCard();
    }

    // Layer settings card
    GraphLayer& layer = document.layers[selectedLayer];

    if (RebelUI::BeginComponentCard("LayerSettings", TR("Layer Settings", "Ajustes de capa"),
                                    RebelUI::Icon::Folder, nullptr, true).open)
    {
        const std::vector<std::string> existingLayers = CollectLayerNames(document);

        if (EditNameCommitted(TR("Name", "Nombre"), layer.name, existingLayers, true))
        {
            markDirty();
        }

        if (ImGui::SliderFloat(TR("Weight", "Peso"), &layer.weight, 0.0f, 1.0f))
        {
            markDirty();
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textSecondary, "%s", TR("Additive", "Aditiva"));
        ImGui::SameLine();

        if (RebelUI::ToggleSwitch("##LayerAdditive", &layer.additive))
        {
            markDirty();
        }

        ImGui::SameLine();
        ImGui::TextColored(pal.textSecondary, "%s", TR("Face only", "Solo cara"));
        ImGui::SameLine();

        if (RebelUI::ToggleSwitch("##LayerFaceOnly", &layer.faceOnly))
        {
            markDirty();
        }

        if (document.layers.size() > 1)
        {
            ImGui::Spacing();

            if (AnimationButton("Remove layer", "Quitar capa", true, RebelUI::Kind::Destructive, false,
                                RebelUI::Icon::Trash))
            {
                pushUndo();
                document.layers.erase(document.layers.begin() + selectedLayer);
                selectedLayer = 0;
                selectedState = 0;
                ui.selectedTransition = -1;
                ui.needsAutoFrame = true;
                markDirty();
                RebelUI::EndComponentCard();
                return;
            }
        }

        RebelUI::EndComponentCard();
    }

    DrawBoneMaskTree(document.layers[selectedLayer], asset, ui, markDirty);
}

void DrawBlendSpaceEditor(AssetManager& assets, const SkinnedModelAsset& asset, GraphState& state,
                          const std::vector<std::string>& parameters, AnimationPlayback& playback,
                          bool graphReady, GraphEditorState& ui, const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();
    const std::vector<std::string> clips = CollectClipChoices(assets, asset);

    if (state.sourceMode == StateSourceMode::BlendSpace1D)
    {
        BlendSpace1D& bs = state.blendSpace1D;

        if (Choose(TR("Parameter", "Parámetro"), bs.parameter, parameters, true))
        {
            markDirty();
        }

        if (RebelUI::Button(TR("Sample", "Muestra"), { 0.0f, 24.0f }, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Plus))
        {
            const float nextX = bs.samples.empty() ? 0.0f : (bs.samples.back().x + 0.5f);
            bs.samples.push_back({ "", nextX, 0.0f });
            ui.selectedBlendSample = static_cast<int>(bs.samples.size()) - 1;
            markDirty();
        }

        // Interactive 1D horizontal sample track
        float minX = 0.0f;
        float maxX = 1.0f;

        for (const BlendSpaceSample& s : bs.samples)
        {
            minX = std::min(minX, s.x);
            maxX = std::max(maxX, s.x);
        }

        if (maxX - minX < 0.01f)
        {
            maxX = minX + 1.0f;
        }

        const float padRange = (maxX - minX) * 0.1f;
        const float lo = minX - padRange;
        const float hi = maxX + padRange;

        const ImVec2 trackPos = ImGui::GetCursorScreenPos();
        const float trackW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
        const float trackH = 42.0f;
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##Blend1DTrack", { trackW, trackH });

        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(trackPos, { trackPos.x + trackW, trackPos.y + trackH },
                            ImGui::GetColorU32(pal.bgInput), pal.rounding);
        draw->AddRect(trackPos, { trackPos.x + trackW, trackPos.y + trackH },
                      ImGui::GetColorU32(pal.borderSubtle), pal.rounding);

        const float midY = trackPos.y + trackH * 0.5f;
        draw->AddLine({ trackPos.x + 8.0f, midY }, { trackPos.x + trackW - 8.0f, midY },
                      ImGui::GetColorU32(pal.borderStrong), 2.0f);

        auto xToScreen = [&](float v) -> float
        {
            return trackPos.x + 10.0f + ((v - lo) / (hi - lo)) * (trackW - 20.0f);
        };

        auto screenToX = [&](float sx) -> float
        {
            const float u = std::clamp((sx - (trackPos.x + 10.0f)) / std::max(1.0f, trackW - 20.0f), 0.0f, 1.0f);
            return lo + u * (hi - lo);
        };

        // Live parameter marker in playGreen
        if (graphReady && !bs.parameter.empty() && playback.values.count(bs.parameter))
        {
            const float liveVal = playback.values.at(bs.parameter);
            const float lx = std::clamp(xToScreen(liveVal), trackPos.x + 4.0f, trackPos.x + trackW - 4.0f);
            draw->AddLine({ lx, trackPos.y + 4.0f }, { lx, trackPos.y + trackH - 4.0f },
                          ImGui::GetColorU32(pal.playGreen), 2.0f);
        }

        // Draggable sample dots
        for (int i = 0; i < static_cast<int>(bs.samples.size()); ++i)
        {
            BlendSpaceSample& sample = bs.samples[i];
            const float sx = xToScreen(sample.x);
            const ImVec2 pt{ sx, midY };
            const bool isSel = (i == ui.selectedBlendSample);

            ImGui::SetCursorScreenPos({ pt.x - 8.0f, pt.y - 8.0f });
            ImGui::PushID(900 + i);
            ImGui::InvisibleButton("##Sample1D", { 16.0f, 16.0f });
            const bool hovered = ImGui::IsItemHovered();

            if (hovered || ImGui::IsItemActive())
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            }

            if (ImGui::IsItemClicked())
            {
                ui.selectedBlendSample = i;
            }

            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
            {
                sample.x = screenToX(ImGui::GetMousePos().x);
                markDirty();
            }

            draw->AddCircleFilled(pt, (isSel || hovered) ? 6.5f : 5.0f,
                                  ImGui::GetColorU32(isSel ? pal.accent : (hovered ? pal.accentHover : pal.textSecondary)),
                                  16);
            ImGui::PopID();
        }

        ImGui::SetCursorScreenPos({ trackPos.x, trackPos.y + trackH + 6.0f });

        if (!bs.samples.empty())
        {
            ui.selectedBlendSample = std::clamp(ui.selectedBlendSample, 0, static_cast<int>(bs.samples.size()) - 1);
            BlendSpaceSample& sel = bs.samples[ui.selectedBlendSample];

            std::string clipVal = sel.clip.empty() ? "" : assets.ResolveKey(sel.clip);

            if (Choose(TR("Sample clip", "Clip muestra"), clipVal, clips))
            {
                sel.clip = ResolveClipGuid(assets, clipVal);
                markDirty();
            }

            if (ImGui::DragFloat("X", &sel.x, 0.02f))
            {
                markDirty();
            }

            if (RebelUI::IconButton("##DelSample1D", RebelUI::Icon::Trash,
                                    TR("Delete sample", "Eliminar muestra"), { 24.0f, 24.0f },
                                    RebelUI::Kind::Destructive))
            {
                bs.samples.erase(bs.samples.begin() + ui.selectedBlendSample);
                ui.selectedBlendSample = std::max(0, ui.selectedBlendSample - 1);
                markDirty();
            }
        }
    }
    else if (state.sourceMode == StateSourceMode::BlendSpace2D)
    {
        BlendSpace2D& bs = state.blendSpace2D;

        if (Choose(TR("Param X", "Parám. X"), bs.parameterX, parameters, true))
        {
            markDirty();
        }

        if (Choose(TR("Param Y", "Parám. Y"), bs.parameterY, parameters, true))
        {
            markDirty();
        }

        if (RebelUI::Button(TR("Sample", "Muestra"), { 0.0f, 24.0f }, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Plus))
        {
            bs.samples.push_back({ "", 0.0f, 0.0f });
            ui.selectedBlendSample = static_cast<int>(bs.samples.size()) - 1;
            markDirty();
        }

        // Interactive 2D grid
        float minX = -1.0f;
        float maxX = 1.0f;
        float minY = -1.0f;
        float maxY = 1.0f;

        for (const BlendSpaceSample& s : bs.samples)
        {
            minX = std::min(minX, s.x);
            maxX = std::max(maxX, s.x);
            minY = std::min(minY, s.y);
            maxY = std::max(maxY, s.y);
        }

        const ImVec2 gridPos = ImGui::GetCursorScreenPos();
        const float gridW = std::max(140.0f, ImGui::GetContentRegionAvail().x);
        const float gridH = 140.0f;
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##Blend2DGrid", { gridW, gridH });

        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(gridPos, { gridPos.x + gridW, gridPos.y + gridH },
                            ImGui::GetColorU32(pal.bgInput), pal.rounding);
        draw->AddRect(gridPos, { gridPos.x + gridW, gridPos.y + gridH },
                      ImGui::GetColorU32(pal.borderSubtle), pal.rounding);

        // Grid lines
        for (int g = 1; g < 4; ++g)
        {
            const float gx = gridPos.x + gridW * (static_cast<float>(g) / 4.0f);
            const float gy = gridPos.y + gridH * (static_cast<float>(g) / 4.0f);
            const ImU32 gCol = ImGui::GetColorU32(g == 2 ? pal.borderStrong : pal.borderSubtle);
            draw->AddLine({ gx, gridPos.y }, { gx, gridPos.y + gridH }, gCol, 1.0f);
            draw->AddLine({ gridPos.x, gy }, { gridPos.x + gridW, gy }, gCol, 1.0f);
        }

        auto toScreen = [&](float vx, float vy) -> ImVec2
        {
            const float ux = (vx - minX) / std::max(0.01f, maxX - minX);
            const float uy = 1.0f - (vy - minY) / std::max(0.01f, maxY - minY);
            return {
                gridPos.x + 10.0f + ux * (gridW - 20.0f),
                gridPos.y + 10.0f + uy * (gridH - 20.0f)
            };
        };

        auto fromScreen = [&](const ImVec2& sp) -> ImVec2
        {
            const float ux = std::clamp((sp.x - (gridPos.x + 10.0f)) / std::max(1.0f, gridW - 20.0f), 0.0f, 1.0f);
            const float uy = std::clamp((sp.y - (gridPos.y + 10.0f)) / std::max(1.0f, gridH - 20.0f), 0.0f, 1.0f);
            return { minX + ux * (maxX - minX), minY + (1.0f - uy) * (maxY - minY) };
        };

        // Live parameter crosshair in playGreen
        if (graphReady)
        {
            const float lx = (!bs.parameterX.empty() && playback.values.count(bs.parameterX))
                                 ? playback.values.at(bs.parameterX)
                                 : 0.0f;
            const float ly = (!bs.parameterY.empty() && playback.values.count(bs.parameterY))
                                 ? playback.values.at(bs.parameterY)
                                 : 0.0f;
            const ImVec2 livePt = toScreen(std::clamp(lx, minX, maxX), std::clamp(ly, minY, maxY));
            const ImU32 green = ImGui::GetColorU32(pal.playGreen);
            draw->AddLine({ livePt.x - 8.0f, livePt.y }, { livePt.x + 8.0f, livePt.y }, green, 2.0f);
            draw->AddLine({ livePt.x, livePt.y - 8.0f }, { livePt.x, livePt.y + 8.0f }, green, 2.0f);
            draw->AddCircle(livePt, 5.0f, green, 16, 1.5f);
        }

        for (int i = 0; i < static_cast<int>(bs.samples.size()); ++i)
        {
            BlendSpaceSample& sample = bs.samples[i];
            const ImVec2 pt = toScreen(sample.x, sample.y);
            const bool isSel = (i == ui.selectedBlendSample);

            ImGui::SetCursorScreenPos({ pt.x - 8.0f, pt.y - 8.0f });
            ImGui::PushID(1100 + i);
            ImGui::InvisibleButton("##Sample2D", { 16.0f, 16.0f });
            const bool hovered = ImGui::IsItemHovered();

            if (hovered || ImGui::IsItemActive())
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }

            if (ImGui::IsItemClicked())
            {
                ui.selectedBlendSample = i;
            }

            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
            {
                const ImVec2 v = fromScreen(ImGui::GetMousePos());
                sample.x = v.x;
                sample.y = v.y;
                markDirty();
            }

            draw->AddCircleFilled(pt, (isSel || hovered) ? 6.0f : 4.5f,
                                  ImGui::GetColorU32(isSel ? pal.accent : (hovered ? pal.accentHover : pal.textSecondary)),
                                  16);
            ImGui::PopID();
        }

        ImGui::SetCursorScreenPos({ gridPos.x, gridPos.y + gridH + 6.0f });

        if (!bs.samples.empty())
        {
            ui.selectedBlendSample = std::clamp(ui.selectedBlendSample, 0, static_cast<int>(bs.samples.size()) - 1);
            BlendSpaceSample& sel = bs.samples[ui.selectedBlendSample];

            std::string clipVal = sel.clip.empty() ? "" : assets.ResolveKey(sel.clip);

            if (Choose(TR("Sample clip", "Clip muestra"), clipVal, clips))
            {
                sel.clip = ResolveClipGuid(assets, clipVal);
                markDirty();
            }

            float xy[2] = { sel.x, sel.y };

            if (ImGui::DragFloat2("XY", xy, 0.02f))
            {
                sel.x = xy[0];
                sel.y = xy[1];
                markDirty();
            }

            if (RebelUI::IconButton("##DelSample2D", RebelUI::Icon::Trash,
                                    TR("Delete sample", "Eliminar muestra"), { 24.0f, 24.0f },
                                    RebelUI::Kind::Destructive))
            {
                bs.samples.erase(bs.samples.begin() + ui.selectedBlendSample);
                ui.selectedBlendSample = std::max(0, ui.selectedBlendSample - 1);
                markDirty();
            }
        }
    }
}

void DrawStateInspector(AssetManager& assets, const SkinnedModelAsset& asset, GraphLayer& layer,
                        int& selectedState, const std::vector<std::string>& parameters,
                        AnimationPlayback& playback, bool graphReady, GraphEditorState& ui,
                        std::string& notice, const std::function<void()>& pushUndo,
                        const std::function<void()>& markDirty)
{
    if (layer.states.empty())
    {
        return;
    }

    const auto pal = ZealUI::BuildPalette();
    selectedState = std::clamp(selectedState, 0, static_cast<int>(layer.states.size()) - 1);
    GraphState& state = layer.states[selectedState];

    if (RebelUI::BeginComponentCard("StateInspector", TR("Selected State", "Estado seleccionado"),
                                    RebelUI::Icon::Play, nullptr, true).open)
    {
        const std::string beforeName = state.name;
        const std::vector<std::string> existingStates = CollectStateNames(layer);

        if (EditNameCommitted(TR("State", "Estado"), state.name, existingStates, true))
        {
            for (GraphTransition& link : layer.transitions)
            {
                if (link.fromState == beforeName)
                {
                    link.fromState = state.name;
                }
            }

            markDirty();
        }

        int mode = static_cast<int>(state.sourceMode);

        if (ImGui::Combo(TR("Source", "Fuente"), &mode,
                         TR("Clip\0Blend Space 1D\0Blend Space 2D\0", "Clip\0Blend Space 1D\0Blend Space 2D\0")))
        {
            state.sourceMode = static_cast<StateSourceMode>(mode);
            markDirty();
        }

        if (state.sourceMode == StateSourceMode::Clip)
        {
            const std::vector<std::string> clips = CollectClipChoices(assets, asset);
            std::string value = state.clip.empty() ? "" : assets.ResolveKey(state.clip);

            if (Choose("Clip", value, clips))
            {
                state.clip = ResolveClipGuid(assets, value);
                markDirty();
            }
        }
        else
        {
            DrawBlendSpaceEditor(assets, asset, state, parameters, playback, graphReady, ui, markDirty);
        }

        if (ImGui::DragFloat(TR("Speed", "Velocidad"), &state.speed, 0.02f, -4.0f, 4.0f, "%.2fx"))
        {
            markDirty();
        }

        if (Choose(TR("Speed param", "Parám. velocidad"), state.speedParameter, parameters, true))
        {
            markDirty();
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textSecondary, "%s", TR("Loop state", "Repetir estado"));
        ImGui::SameLine();

        if (RebelUI::ToggleSwitch("##LoopState", &state.loop))
        {
            markDirty();
        }

        if (layer.states.size() > 1)
        {
            ImGui::Spacing();

            if (AnimationButton("Remove state", "Quitar estado", true, RebelUI::Kind::Destructive, false,
                                RebelUI::Icon::Trash))
            {
                DeleteStateAt(layer, selectedState, selectedState, ui, notice, pushUndo, markDirty);
            }
        }

        RebelUI::EndComponentCard();
    }
}

void DrawTransitionInspector(GraphLayer& layer, int selectedState, const std::vector<std::string>& parameters,
                             GraphEditorState& ui, const std::function<void()>& pushUndo,
                             const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;

    if (RebelUI::BeginComponentCard("TransitionInspector", TR("Transitions", "Transiciones"),
                                    RebelUI::Icon::Transform, nullptr, true).open)
    {
        if (AnimationButton("Transition", "Transición", layer.states.size() > 1, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Plus))
        {
            pushUndo();
            GraphTransition link;
            link.from = selectedState;
            link.to = (selectedState + 1) % static_cast<int>(layer.states.size());
            link.comparison = 3;
            layer.transitions.push_back(link);
            ui.selectedTransition = static_cast<int>(layer.transitions.size()) - 1;
            markDirty();
        }

        ImGui::SameLine();

        if (AnimationButton("Any State", "Cualquier estado", !layer.states.empty(), RebelUI::Kind::Utility, false,
                            RebelUI::Icon::Plus))
        {
            pushUndo();
            GraphTransition link;
            link.from = 0;
            link.to = selectedState;
            link.fromState = "*";
            link.comparison = 0;
            link.threshold = 0.5f;
            layer.transitions.push_back(link);
            ui.selectedTransition = static_cast<int>(layer.transitions.size()) - 1;
            markDirty();
        }

        int removeIndex = -1;

        for (int i = 0; i < static_cast<int>(layer.transitions.size()); ++i)
        {
            GraphTransition& link = layer.transitions[i];
            const bool isSelected = (i == ui.selectedTransition);
            const bool belongsToState = (link.fromState != "*" && link.from == selectedState);

            if (!isSelected && !belongsToState && link.fromState != "*")
            {
                continue;
            }

            if (!isSelected && ui.selectedTransition >= 0 &&
                ui.selectedTransition < static_cast<int>(layer.transitions.size()))
            {
                continue;
            }

            ImGui::PushID(1500 + i);
            ImGui::Separator();

            const char* fromLabel = (link.fromState == "*")
                                        ? TR("Any State", "Cualquier estado")
                                        : (link.from >= 0 && link.from < static_cast<int>(layer.states.size())
                                               ? layer.states[link.from].name.c_str()
                                               : "?");
            const char* toLabel = (link.to >= 0 && link.to < static_cast<int>(layer.states.size()))
                                      ? layer.states[link.to].name.c_str()
                                      : "?";

            ImGui::TextColored(link.fromState == "*" ? pal.infoBlue : pal.accent, "%s -> %s", fromLabel, toLabel);

            if (ImGui::BeginCombo(TR("To", "Destino"), toLabel))
            {
                for (int j = 0; j < static_cast<int>(layer.states.size()); ++j)
                {
                    if (ImGui::Selectable(layer.states[j].name.c_str(), link.to == j))
                    {
                        link.to = j;
                        markDirty();
                    }
                }

                ImGui::EndCombo();
            }

            if (ImGui::DragFloat(TR("Fade", "Fundido"), &link.seconds, 0.01f, 0.0f, 60.0f, "%.2f s"))
            {
                markDirty();
            }

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(pal.textSecondary, "%s", TR("Exit time", "Tiempo de salida"));
            ImGui::SameLine();

            if (RebelUI::ToggleSwitch("##HasExitTime", &link.hasExitTime))
            {
                markDirty();
            }

            if (link.hasExitTime)
            {
                if (ImGui::SliderFloat(TR("Exit at", "Salir en"), &link.exitTime, 0.0f, 1.0f, "%.2f"))
                {
                    markDirty();
                }
            }

            // Multi-condition AND list
            if (link.conditions.empty() && link.comparison != 3 && !link.parameter.empty())
            {
                link.conditions.push_back({ link.parameter, link.comparison, link.threshold });
            }

            ImGui::TextColored(pal.textSecondary, "%s", TR("Conditions (AND)", "Condiciones (Y)"));
            ImGui::SameLine();

            if (RebelUI::SmallButton(TR("Condition", "Condición"), RebelUI::Icon::Plus))
            {
                GraphCondition cond;
                cond.parameter = parameters.empty() ? "" : parameters.front();
                cond.comparison = 0;
                cond.threshold = 0.5f;
                link.conditions.push_back(cond);
                SyncLegacyTransitionFields(link);
                markDirty();
            }

            int removeCond = -1;

            for (int c = 0; c < static_cast<int>(link.conditions.size()); ++c)
            {
                GraphCondition& cond = link.conditions[c];
                ImGui::PushID(2000 + c);

                const float availW = ImGui::GetContentRegionAvail().x;
                const float trashW = 24.0f;
                const bool hasThresh = (cond.comparison != 3);
                const float threshW = hasThresh ? 48.0f : 0.0f;
                const float opW = hasThresh ? 66.0f : 78.0f;
                const int gaps = hasThresh ? 3 : 2;
                const float paramW = std::max(54.0f, availW - opW - threshW - trashW - spacing * static_cast<float>(gaps));

                ImGui::SetNextItemWidth(paramW);

                if (Choose("##CondParam", cond.parameter, parameters, false))
                {
                    SyncLegacyTransitionFields(link);
                    markDirty();
                }

                ImGui::SameLine();
                ImGui::SetNextItemWidth(opW);

                if (ImGui::Combo("##CondOp", &cond.comparison,
                                 TR("Above\0Below\0Equal\0At end\0", "Mayor\0Menor\0Igual\0Al terminar\0")))
                {
                    SyncLegacyTransitionFields(link);
                    markDirty();
                }

                if (hasThresh)
                {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(threshW);

                    if (ImGui::DragFloat("##CondThresh", &cond.threshold, 0.02f))
                    {
                        SyncLegacyTransitionFields(link);
                        markDirty();
                    }
                }

                ImGui::SameLine();

                if (RebelUI::IconButton("##DelCond", RebelUI::Icon::Trash,
                                        TR("Remove condition", "Quitar condición"), { 22.0f, 22.0f },
                                        RebelUI::Kind::Destructive))
                {
                    removeCond = c;
                }

                ImGui::PopID();
            }

            if (removeCond >= 0)
            {
                link.conditions.erase(link.conditions.begin() + removeCond);
                SyncLegacyTransitionFields(link);
                markDirty();
            }

            if (AnimationButton("Remove transition", "Quitar transición", true, RebelUI::Kind::Destructive, false,
                                RebelUI::Icon::Trash))
            {
                removeIndex = i;
            }

            ImGui::PopID();
        }

        if (removeIndex >= 0)
        {
            DeleteTransitionAt(layer, removeIndex, ui, pushUndo, markDirty);
        }

        RebelUI::EndComponentCard();
    }
}

struct ComputedTransition
{
    int index = -1;
    bool isAny = false;
    bool isSelf = false;
    bool isSelected = false;
    bool isCrossfading = false;
    ImVec2 p0{};
    ImVec2 p1{};
    ImVec2 p2{};
    ImVec2 p3{};
    ImVec2 mid{};
    ImVec2 pillMin{};
    ImVec2 pillMax{};
    std::string summary;
};

void DrawGraphCanvas(GraphLayer& layer, int& selectedState, int selectedLayer, AnimationPlayback& playback,
                     bool graphReady, GraphEditorState& ui, std::string& notice,
                     const std::function<void()>& pushUndo, const std::function<void()>& markDirty)
{
    const auto pal = ZealUI::BuildPalette();
    const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    const ImVec2 canvasSize = ImGui::GetContentRegionAvail();

    if (canvasSize.x < 40.0f || canvasSize.y < 40.0f)
    {
        return;
    }

    if (ui.needsAutoFrame)
    {
        FrameAllNodes(layer, ui, canvasSize);
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 canvasMax{ canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y };

    draw->PushClipRect(canvasPos, canvasMax, true);
    draw->AddRectFilled(canvasPos, canvasMax, ImGui::GetColorU32(pal.bgInput), pal.rounding);

    // Pan & Zoom grid in pal.borderSubtle
    const float gridStep = 28.0f * ui.zoom;
    const ImU32 gridCol = ImGui::GetColorU32(ImVec4(pal.borderSubtle.x, pal.borderSubtle.y, pal.borderSubtle.z, 0.35f));

    for (float x = std::fmod(ui.pan.x, gridStep); x < canvasSize.x; x += gridStep)
    {
        draw->AddLine({ canvasPos.x + x, canvasPos.y }, { canvasPos.x + x, canvasMax.y }, gridCol, 1.0f);
    }

    for (float y = std::fmod(ui.pan.y, gridStep); y < canvasSize.y; y += gridStep)
    {
        draw->AddLine({ canvasPos.x, canvasPos.y + y }, { canvasMax.x, canvasPos.y + y }, gridCol, 1.0f);
    }

    const bool popupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    const bool canvasHovered = !popupOpen && ImGui::IsMouseHoveringRect(canvasPos, canvasMax) &&
                               ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const bool canvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    const ImGuiIO& io = ImGui::GetIO();

    // Zoom with Mouse Wheel around cursor
    if (canvasHovered && io.MouseWheel != 0.0f)
    {
        const float oldZoom = ui.zoom;
        ui.zoom = std::clamp(ui.zoom * std::pow(1.12f, io.MouseWheel), 0.5f, 2.0f);
        const ImVec2 mouseRel{ io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y };
        const float ratio = ui.zoom / oldZoom;
        ui.pan.x = mouseRel.x - (mouseRel.x - ui.pan.x) * ratio;
        ui.pan.y = mouseRel.y - (mouseRel.y - ui.pan.y) * ratio;
    }

    // Continuous pan with MMB or Alt+LMB (captured from press until mouse release)
    if (canvasHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
                          (io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))))
    {
        ui.panning = true;
    }

    if (ui.panning)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            ui.pan.x += io.MouseDelta.x;
            ui.pan.y += io.MouseDelta.y;
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
        else
        {
            ui.panning = false;
        }
    }

    auto worldToScreen = [&](ImVec2 p) -> ImVec2
    {
        return { canvasPos.x + ui.pan.x + p.x * ui.zoom, canvasPos.y + ui.pan.y + p.y * ui.zoom };
    };

    auto screenToWorld = [&](ImVec2 p) -> ImVec2
    {
        return { (p.x - canvasPos.x - ui.pan.x) / ui.zoom, (p.y - canvasPos.y - ui.pan.y) / ui.zoom };
    };

    const ImVec2 nodeSize{ kNodeWidth * ui.zoom, kNodeHeight * ui.zoom };
    const float borderBand = std::clamp(8.0f * ui.zoom, 6.0f, 11.0f);

    auto nodeRect = [&](int nodeId) -> std::pair<ImVec2, ImVec2>
    {
        const ImVec2 base = (nodeId == kAnyStateNodeId)
                                ? ui.anyStatePos
                                : ImVec2(layer.states[nodeId].x, layer.states[nodeId].y);
        const ImVec2 tl = worldToScreen(base);
        return { tl, { tl.x + nodeSize.x, tl.y + nodeSize.y } };
    };

    const bool hasLiveLayer = graphReady && selectedLayer >= 0 &&
                              selectedLayer < static_cast<int>(playback.layers.size());
    const int liveState = hasLiveLayer ? playback.layers[selectedLayer].state : -1;
    const int livePrev = hasLiveLayer ? playback.layers[selectedLayer].previous : -1;
    const float liveFade = hasLiveLayer ? playback.layers[selectedLayer].fade : 0.0f;
    const float liveNormTime = graphReady ? playback.StateNormalizedTime(layer.name) : 0.0f;

    // Group transitions by unordered node pair for clean parallel-edge lane shifting
    std::map<std::pair<int, int>, std::vector<int>> pairGroups;

    for (int i = 0; i < static_cast<int>(layer.transitions.size()); ++i)
    {
        const GraphTransition& link = layer.transitions[i];
        const bool isAny = (link.fromState == "*");
        const int fromId = isAny ? kAnyStateNodeId : link.from;
        const int toId = link.to;

        if ((!isAny && (fromId < 0 || fromId >= static_cast<int>(layer.states.size()))) ||
            toId < 0 || toId >= static_cast<int>(layer.states.size()))
        {
            continue;
        }

        const std::pair<int, int> key{ std::min(fromId, toId), std::max(fromId, toId) };
        pairGroups[key].push_back(i);
    }

    // Precompute edge-to-edge Bezier curves and pill rects
    std::vector<ComputedTransition> computedTransitions;
    computedTransitions.reserve(layer.transitions.size());

    for (int i = 0; i < static_cast<int>(layer.transitions.size()); ++i)
    {
        const GraphTransition& link = layer.transitions[i];
        const bool isAny = (link.fromState == "*");
        const int fromId = isAny ? kAnyStateNodeId : link.from;
        const int toId = link.to;

        if ((!isAny && (fromId < 0 || fromId >= static_cast<int>(layer.states.size()))) ||
            toId < 0 || toId >= static_cast<int>(layer.states.size()))
        {
            continue;
        }

        const std::pair<int, int> pairKey{ std::min(fromId, toId), std::max(fromId, toId) };
        const auto& group = pairGroups[pairKey];
        int laneIdx = 0;

        for (int g = 0; g < static_cast<int>(group.size()); ++g)
        {
            if (group[g] == i)
            {
                laneIdx = g;
                break;
            }
        }

        const int laneCount = static_cast<int>(group.size());
        const auto [aMin, aMax] = nodeRect(fromId);
        const auto [bMin, bMax] = nodeRect(toId);
        const ImVec2 aCenter{ (aMin.x + aMax.x) * 0.5f, (aMin.y + aMax.y) * 0.5f };
        const ImVec2 bCenter{ (bMin.x + bMax.x) * 0.5f, (bMin.y + bMax.y) * 0.5f };

        ComputedTransition ct;
        ct.index = i;
        ct.isAny = isAny;
        ct.isSelf = (!isAny && fromId == toId);
        ct.isSelected = (i == ui.selectedTransition);
        ct.isCrossfading = hasLiveLayer && liveFade > 0.0f && liveState == toId &&
                           (isAny || livePrev == fromId);

        if (ct.isSelf)
        {
            const float spread = 20.0f * ui.zoom;
            const float loopH = (44.0f + static_cast<float>(laneIdx) * 18.0f) * ui.zoom;
            ct.p0 = { aCenter.x - spread, aMin.y };
            ct.p3 = { aCenter.x + spread, aMin.y };
            ct.p1 = { ct.p0.x - 24.0f * ui.zoom, aMin.y - loopH };
            ct.p2 = { ct.p3.x + 24.0f * ui.zoom, aMin.y - loopH };
        }
        else
        {
            const auto [loMin, loMax] = nodeRect(pairKey.first);
            const auto [hiMin, hiMax] = nodeRect(pairKey.second);
            const ImVec2 loC{ (loMin.x + loMax.x) * 0.5f, (loMin.y + loMax.y) * 0.5f };
            const ImVec2 hiC{ (hiMin.x + hiMax.x) * 0.5f, (hiMin.y + hiMax.y) * 0.5f };
            const float cdx = hiC.x - loC.x;
            const float cdy = hiC.y - loC.y;
            const float clen = std::max(1.0f, std::hypot(cdx, cdy));
            const ImVec2 canonPerp{ -cdy / clen, cdx / clen };

            const float laneUnit = (static_cast<float>(laneIdx) - 0.5f * static_cast<float>(laneCount - 1));
            const float laneShift = laneUnit * 12.0f * ui.zoom * 2.0f;

            const EdgeAnchor exitAnchor = IntersectRectEdge(aMin, aMax, bCenter);
            const EdgeAnchor entryAnchor = IntersectRectEdge(bMin, bMax, aCenter);

            ct.p0 = ShiftPointOnRectEdge(aMin, aMax, exitAnchor, canonPerp, laneShift);
            ct.p3 = ShiftPointOnRectEdge(bMin, bMax, entryAnchor, canonPerp, laneShift);

            const float edgeDist = std::hypot(ct.p3.x - ct.p0.x, ct.p3.y - ct.p0.y);
            const float handleLen = std::clamp(edgeDist * 0.34f, 22.0f * ui.zoom, 88.0f * ui.zoom);
            const float minBow = (laneCount > 1) ? (laneUnit * 32.0f) : 0.0f;
            const float laneBow = (std::fabs(laneShift * 0.85f) > std::fabs(minBow)) ? (laneShift * 0.85f) : minBow;

            ct.p1 = {
                ct.p0.x + exitAnchor.normal.x * handleLen + canonPerp.x * laneBow,
                ct.p0.y + exitAnchor.normal.y * handleLen + canonPerp.y * laneBow
            };
            ct.p2 = {
                ct.p3.x + entryAnchor.normal.x * handleLen + canonPerp.x * laneBow,
                ct.p3.y + entryAnchor.normal.y * handleLen + canonPerp.y * laneBow
            };
        }

        ct.mid = EvalCubicBezier(ct.p0, ct.p1, ct.p2, ct.p3, 0.5f);
        ct.summary = TransitionSummary(link);
        const ImVec2 labelSz = ImGui::CalcTextSize(ct.summary.c_str());
        const float pillHalfW = labelSz.x * 0.5f + 6.0f;
        const float pillHalfH = labelSz.y * 0.5f + 3.0f;
        ImVec2 pillCenter = ct.mid;

        if (!ct.isSelf && laneCount > 1)
        {
            const float laneUnit = (static_cast<float>(laneIdx) - 0.5f * static_cast<float>(laneCount - 1));
            const auto [loMin, loMax] = nodeRect(pairKey.first);
            const auto [hiMin, hiMax] = nodeRect(pairKey.second);
            const ImVec2 loC{ (loMin.x + loMax.x) * 0.5f, (loMin.y + loMax.y) * 0.5f };
            const ImVec2 hiC{ (hiMin.x + hiMax.x) * 0.5f, (hiMin.y + hiMax.y) * 0.5f };
            const float cdx = hiC.x - loC.x;
            const float cdy = hiC.y - loC.y;
            const float clen = std::max(1.0f, std::hypot(cdx, cdy));
            const ImVec2 canonPerp{ -cdy / clen, cdx / clen };
            const float extraOffset = laneUnit * (pillHalfH + 6.0f);
            pillCenter.x += canonPerp.x * extraOffset;
            pillCenter.y += canonPerp.y * extraOffset;
        }

        ct.pillMin = { pillCenter.x - pillHalfW, pillCenter.y - pillHalfH };
        ct.pillMax = { pillCenter.x + pillHalfW, pillCenter.y + pillHalfH };

        computedTransitions.push_back(std::move(ct));
    }

    // Post-pass pill de-overlap so condition pills never collide at any zoom level
    for (int pass = 0; pass < 4; ++pass)
    {
        for (size_t a = 0; a < computedTransitions.size(); ++a)
        {
            for (size_t b = a + 1; b < computedTransitions.size(); ++b)
            {
                ComputedTransition& ta = computedTransitions[a];
                ComputedTransition& tb = computedTransitions[b];
                const float pad = 3.0f;
                const bool overlapX = (ta.pillMin.x - pad < tb.pillMax.x) && (ta.pillMax.x + pad > tb.pillMin.x);
                const bool overlapY = (ta.pillMin.y - pad < tb.pillMax.y) && (ta.pillMax.y + pad > tb.pillMin.y);

                if (overlapX && overlapY)
                {
                    const float caY = (ta.pillMin.y + ta.pillMax.y) * 0.5f;
                    const float cbY = (tb.pillMin.y + tb.pillMax.y) * 0.5f;
                    const float targetSep = ((ta.pillMax.y - ta.pillMin.y) + (tb.pillMax.y - tb.pillMin.y)) * 0.5f + pad;
                    const float curSep = std::fabs(cbY - caY);
                    const float push = (targetSep - curSep) * 0.5f + 0.5f;
                    const float dir = (cbY >= caY) ? 1.0f : -1.0f;
                    ta.pillMin.y -= dir * push;
                    ta.pillMax.y -= dir * push;
                    tb.pillMin.y += dir * push;
                    tb.pillMax.y += dir * push;
                }
            }
        }
    }

    // Strict Z-order picking (top to bottom):
    // 1. Transition condition pills
    // 2. Node outer perimeter border ring
    // 3. Node inner core body
    // 4. Transition Bezier curve (dist <= 8px)
    // 5. Empty canvas
    enum class HitKind
    {
        None,
        Pill,
        NodeBorder,
        NodeBody,
        TransitionCurve
    };

    HitKind hitKind = HitKind::None;
    int hitId = -2;
    int hoveredTargetState = -2;

    if (canvasHovered && !ui.panning)
    {
        // Track hoveredTargetState independently for visual feedback while connecting
        for (int i = static_cast<int>(layer.states.size()) - 1; i >= 0; --i)
        {
            const auto [nMin, nMax] = nodeRect(i);

            if (ImGui::IsMouseHoveringRect(nMin, nMax))
            {
                hoveredTargetState = i;
                break;
            }
        }

        // Z1: Pills (reverse draw order)
        for (int idx = static_cast<int>(computedTransitions.size()) - 1; idx >= 0; --idx)
        {
            const ComputedTransition& ct = computedTransitions[idx];

            if (ImGui::IsMouseHoveringRect(ct.pillMin, ct.pillMax))
            {
                hitKind = HitKind::Pill;
                hitId = ct.index;
                break;
            }
        }

        // Z2 & Z3: Nodes (states top-most, then Any State)
        if (hitKind == HitKind::None)
        {
            auto testNodeHit = [&](int nodeId) -> bool
            {
                const auto [nMin, nMax] = nodeRect(nodeId);

                if (!ImGui::IsMouseHoveringRect(nMin, nMax))
                {
                    return false;
                }

                const ImVec2 coreMin{ nMin.x + borderBand, nMin.y + borderBand };
                const ImVec2 coreMax{ nMax.x - borderBand, nMax.y - borderBand };
                const bool inCore = (coreMin.x < coreMax.x && coreMin.y < coreMax.y) &&
                                    ImGui::IsMouseHoveringRect(coreMin, coreMax);
                hitKind = inCore ? HitKind::NodeBody : HitKind::NodeBorder;
                hitId = nodeId;
                return true;
            };

            bool foundNode = false;

            for (int i = static_cast<int>(layer.states.size()) - 1; i >= 0; --i)
            {
                if (testNodeHit(i))
                {
                    foundNode = true;
                    break;
                }
            }

            if (!foundNode)
            {
                testNodeHit(kAnyStateNodeId);
            }
        }

        // Z4: Transition Bezier curves (dist <= 8px)
        if (hitKind == HitKind::None)
        {
            float bestDist = 8.0f;

            for (const ComputedTransition& ct : computedTransitions)
            {
                const float d = DistanceToCubicBezier(io.MousePos, ct.p0, ct.p1, ct.p2, ct.p3);

                if (d <= bestDist)
                {
                    bestDist = d;
                    hitKind = HitKind::TransitionCurve;
                    hitId = ct.index;
                }
            }
        }
    }

    // Cursor feedback for 2-zone outer perimeter ring
    if (!ui.panning && !ui.connecting && hitKind == HitKind::NodeBorder)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    // Allow Escape to cancel an active connection drag even while the canvas InvisibleButton is held
    if ((canvasHovered || canvasFocused) && !popupOpen && !io.WantTextInput && ui.connecting &&
        ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ui.connecting = false;
        ui.connectFromNode = -2;
        ui.connectFromContextMenu = false;
        ui.connectDraggedAway = false;
    }

    // Keyboard shortcuts (guarded by !io.WantTextInput && !ImGui::IsAnyItemActive())
    if ((canvasHovered || canvasFocused) && !popupOpen && !io.WantTextInput && !ImGui::IsAnyItemActive())
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            if (ui.connecting)
            {
                ui.connecting = false;
                ui.connectFromNode = -2;
                ui.connectFromContextMenu = false;
            }
            else if (ui.renamingNode != -2)
            {
                ui.renamingNode = -2;
            }
            else if (ui.selectedTransition >= 0)
            {
                ui.selectedTransition = -1;
            }
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace))
        {
            if (ui.selectedTransition >= 0 &&
                ui.selectedTransition < static_cast<int>(layer.transitions.size()))
            {
                DeleteTransitionAt(layer, ui.selectedTransition, ui, pushUndo, markDirty);
            }
            else if (selectedState >= 0 && selectedState < static_cast<int>(layer.states.size()))
            {
                DeleteStateAt(layer, selectedState, selectedState, ui, notice, pushUndo, markDirty);
            }
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_F) && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift)
        {
            FrameAllNodes(layer, ui, canvasSize);
        }
        else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D))
        {
            if (selectedState >= 0 && selectedState < static_cast<int>(layer.states.size()))
            {
                DuplicateStateAt(layer, selectedState, selectedState, ui, pushUndo, markDirty);
            }
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_F2))
        {
            if (selectedState >= 0 && selectedState < static_cast<int>(layer.states.size()))
            {
                BeginInlineRename(layer, selectedState, ui);
            }
        }
    }

    // Handle Left-Click actions according to strict Z-order
    if (canvasHovered && !ui.panning && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        if (ui.connecting && ui.connectFromContextMenu)
        {
            // Finish context-menu "Make Transition" on clicked target state
            if (hoveredTargetState >= 0 && hoveredTargetState < static_cast<int>(layer.states.size()))
            {
                pushUndo();
                GraphTransition link;
                link.to = hoveredTargetState;

                if (ui.connectFromNode == kAnyStateNodeId)
                {
                    link.from = 0;
                    link.fromState = "*";
                    link.comparison = 0;
                    link.threshold = 0.5f;
                }
                else
                {
                    link.from = ui.connectFromNode;
                    link.comparison = 3;
                }

                layer.transitions.push_back(link);
                ui.selectedTransition = static_cast<int>(layer.transitions.size()) - 1;
                markDirty();
            }

            ui.connecting = false;
            ui.connectFromNode = -2;
            ui.connectFromContextMenu = false;
        }
        else if (hitKind == HitKind::Pill || hitKind == HitKind::TransitionCurve)
        {
            ui.selectedTransition = hitId;
            ui.renamingNode = -2;
        }
        else if (hitKind == HitKind::NodeBorder)
        {
            ui.connecting = true;
            ui.connectFromNode = hitId;
            ui.connectFromContextMenu = false;
            ui.connectStartMouse = io.MousePos;
            ui.connectDraggedAway = false;
            ui.renamingNode = -2;
        }
        else if (hitKind == HitKind::NodeBody)
        {
            if (io.KeyShift)
            {
                ui.connecting = true;
                ui.connectFromNode = hitId;
                ui.connectFromContextMenu = false;
                ui.connectStartMouse = io.MousePos;
                ui.connectDraggedAway = false;
            }
            else if (hitId >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                selectedState = hitId;
                ui.selectedTransition = -1;
                BeginInlineRename(layer, hitId, ui);
            }
            else
            {
                if (hitId >= 0)
                {
                    selectedState = hitId;
                    ui.selectedTransition = -1;
                }

                ui.draggingNode = hitId;
                ui.dragUndoPushed = false;
                ui.dragMoved = false;
                ui.renamingNode = -2;
            }
        }
        else
        {
            // Empty canvas click
            ui.selectedTransition = -1;
            ui.renamingNode = -2;
        }
    }

    // Handle Right-Click context menu triggers according to strict Z-order
    if (canvasHovered && !ui.panning && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        if (ui.connecting)
        {
            ui.connecting = false;
            ui.connectFromNode = -2;
            ui.connectFromContextMenu = false;
        }
        else if (hitKind == HitKind::Pill || hitKind == HitKind::TransitionCurve)
        {
            ui.selectedTransition = hitId;
            ui.contextTransitionIdx = hitId;
            ImGui::OpenPopup("##GraphTransCtx");
        }
        else if (hitKind == HitKind::NodeBorder || hitKind == HitKind::NodeBody)
        {
            ui.contextNodeId = hitId;

            if (hitId >= 0)
            {
                selectedState = hitId;
                ui.selectedTransition = -1;
                ImGui::OpenPopup("##GraphNodeCtx");
            }
            else
            {
                ImGui::OpenPopup("##GraphAnyStateCtx");
            }
        }
        else
        {
            ui.contextClickWorld = screenToWorld(io.MousePos);
            ImGui::OpenPopup("##GraphCanvasCtx");
        }
    }

    // --- LAYER 2: Draw transition curves, arrowheads at target entry edge, and crossfade pulse ---
    for (const ComputedTransition& ct : computedTransitions)
    {
        const bool isHovered = (hitKind == HitKind::TransitionCurve || hitKind == HitKind::Pill) &&
                               hitId == ct.index;
        const ImU32 lineCol = ImGui::GetColorU32(ct.isCrossfading ? pal.playGreen
                                                 : ct.isSelected  ? pal.accent
                                                 : isHovered      ? pal.accentHover
                                                 : ct.isAny       ? pal.infoBlue
                                                                  : pal.textMuted);
        const float thickness = (ct.isSelected || ct.isCrossfading || isHovered) ? 2.6f : 1.8f;

        draw->AddBezierCubic(ct.p0, ct.p1, ct.p2, ct.p3, lineCol, thickness, 24);

        // Directional arrowhead cleanly at target entry edge (p3)
        ImVec2 endTan = EvalCubicBezierTangent(ct.p0, ct.p1, ct.p2, ct.p3, 0.98f);

        if (std::hypot(endTan.x, endTan.y) < 1e-3f)
        {
            endTan = { ct.p3.x - ct.p2.x, ct.p3.y - ct.p2.y };
        }

        const float angle = std::atan2(endTan.y, endTan.x);
        const float arrowLen = 9.5f * ui.zoom;
        const ImVec2 tip = ct.p3;

        draw->AddTriangleFilled(
            tip,
            { tip.x - std::cos(angle - 0.45f) * arrowLen, tip.y - std::sin(angle - 0.45f) * arrowLen },
            { tip.x - std::cos(angle + 0.45f) * arrowLen, tip.y - std::sin(angle + 0.45f) * arrowLen },
            lineCol);

        // Animated playGreen pulse during live crossfade
        if (ct.isCrossfading)
        {
            const float pulseT = std::fmod(static_cast<float>(ImGui::GetTime()) * 1.6f, 1.0f);
            const ImVec2 pulsePt = EvalCubicBezier(ct.p0, ct.p1, ct.p2, ct.p3, pulseT);
            ImVec4 glow = pal.playGreen;
            glow.w = 0.35f;
            draw->AddCircleFilled(pulsePt, 8.5f * ui.zoom, ImGui::GetColorU32(glow), 16);
            draw->AddCircleFilled(pulsePt, 4.5f * ui.zoom, ImGui::GetColorU32(pal.playGreen), 16);
        }
    }

    // --- LAYER 3: Draw 2-zone Unreal-style nodes ---
    auto drawNode = [&](int nodeId, const char* title, const char* badge, bool isAny, bool isActive, bool isSel,
                        bool isEntry)
    {
        const auto [nMin, nMax] = nodeRect(nodeId);
        const ImVec2 coreMin{ nMin.x + borderBand, nMin.y + borderBand };
        const ImVec2 coreMax{ nMax.x - borderBand, nMax.y - borderBand };
        const float rounding = pal.rounding;

        const bool borderHot = !ui.connecting && hitKind == HitKind::NodeBorder && hitId == nodeId;
        const bool isConnectTarget = ui.connecting && !isAny && hoveredTargetState == nodeId &&
                                     (nodeId != ui.connectFromNode || ui.connectDraggedAway);

        // Outer perimeter ring background
        ImVec4 outerFill = pal.bgCardHeader;

        if (isConnectTarget)
        {
            outerFill = pal.accentSoft;
        }
        else if (borderHot)
        {
            outerFill = pal.accentSoft;
        }

        const ImVec4 borderCol = isConnectTarget ? pal.accentHover
                                 : borderHot     ? pal.accent
                                 : isActive      ? pal.playGreen
                                 : isAny         ? pal.infoBlue
                                 : isSel         ? pal.accentBorder
                                                 : pal.borderSubtle;
        const float borderThick = (isConnectTarget || borderHot || isActive || isAny || isSel) ? 2.2f : 1.0f;

        draw->AddRectFilled(nMin, nMax, ImGui::GetColorU32(outerFill), rounding);

        // Inner core card (inset ~8px)
        const ImVec4 coreFill = isSel ? pal.accentSoft : pal.bgCard;

        if (coreMin.x < coreMax.x && coreMin.y < coreMax.y)
        {
            draw->AddRectFilled(coreMin, coreMax, ImGui::GetColorU32(coreFill), std::max(2.0f, rounding - 2.0f));
            draw->AddRect(coreMin, coreMax,
                          ImGui::GetColorU32(borderHot ? pal.accentBorder : pal.borderSubtle),
                          std::max(2.0f, rounding - 2.0f), 0, 1.0f);
        }

        draw->AddRect(nMin, nMax, ImGui::GetColorU32(borderCol), rounding, 0, borderThick);

        // Live active progress bar along bottom of node
        if (isActive)
        {
            const float barH = 3.5f;
            const float fillW = (nMax.x - nMin.x - 6.0f) * std::clamp(liveNormTime, 0.0f, 1.0f);
            draw->AddRectFilled({ nMin.x + 3.0f, nMax.y - barH - 2.0f },
                                { nMin.x + 3.0f + fillW, nMax.y - 2.0f },
                                ImGui::GetColorU32(pal.playGreen), 1.5f);
        }

        // Inline rename input or node title
        if (!isAny && ui.renamingNode == nodeId)
        {
            ImGui::SetCursorScreenPos({ coreMin.x + 2.0f, nMin.y + (nodeSize.y - ImGui::GetFrameHeight()) * 0.5f });
            ImGui::SetNextItemWidth(std::max(40.0f, coreMax.x - coreMin.x - 4.0f));

            if (ui.renameFocusPending)
            {
                ImGui::SetKeyboardFocusHere();
                ui.renameFocusPending = false;
            }

            const bool enterPressed = ImGui::InputText(
                "##InlineStateRename", ui.renameBuf, sizeof(ui.renameBuf),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            const bool deactivated = ImGui::IsItemDeactivatedAfterEdit();

            if (enterPressed || deactivated)
            {
                const std::string trimmed = TrimWhitespace(ui.renameBuf);
                const std::vector<std::string> existing = CollectStateNames(layer);
                const std::string beforeName = layer.states[nodeId].name;

                if (!trimmed.empty() && trimmed != beforeName &&
                    std::find(existing.begin(), existing.end(), trimmed) == existing.end())
                {
                    pushUndo();
                    layer.states[nodeId].name = trimmed;

                    for (GraphTransition& link : layer.transitions)
                    {
                        if (link.fromState == beforeName)
                        {
                            link.fromState = trimmed;
                        }
                    }

                    markDirty();
                }

                ui.renamingNode = -2;
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsItemDeactivated())
            {
                ui.renamingNode = -2;
            }
        }
        else
        {
            float rightReserve = 12.0f;

            // Optional Entry tag on state 0
            if (isEntry)
            {
                const char* entryText = TR("Entry", "Inicio");
                const ImVec2 eSz = ImGui::CalcTextSize(entryText);
                const ImVec2 eMax{ nMax.x - borderBand - 2.0f, nMin.y + borderBand + eSz.y + 1.0f };
                const ImVec2 eMin{ eMax.x - eSz.x - 6.0f, nMin.y + borderBand - 1.0f };
                draw->AddRectFilled(eMin, eMax, ImGui::GetColorU32(pal.bgCardHeader), 3.0f);
                draw->AddRect(eMin, eMax, ImGui::GetColorU32(pal.playGreen), 3.0f);
                draw->AddText({ eMin.x + 3.0f, eMin.y + 1.0f }, ImGui::GetColorU32(pal.playGreen), entryText);
                rightReserve = std::max(rightReserve, (nMax.x - eMin.x) + 4.0f);
            }

            // Optional 1D / 2D Blend Space badge
            if (badge && badge[0] != '\0')
            {
                const ImVec2 bSz = ImGui::CalcTextSize(badge);
                const ImVec2 bMax{ nMax.x - borderBand - 2.0f, nMax.y - borderBand + 1.0f };
                const ImVec2 bMin{ bMax.x - bSz.x - 6.0f, bMax.y - bSz.y - 2.0f };
                draw->AddRectFilled(bMin, bMax, ImGui::GetColorU32(pal.bgCardHeader), 3.0f);
                draw->AddRect(bMin, bMax, ImGui::GetColorU32(pal.infoBlue), 3.0f);
                draw->AddText({ bMin.x + 3.0f, bMin.y + 1.0f }, ImGui::GetColorU32(pal.infoBlue), badge);
                rightReserve = std::max(rightReserve, (nMax.x - bMin.x) + 4.0f);
            }

            const ImVec2 textSz = ImGui::CalcTextSize(title);
            const ImVec2 textPos{ coreMin.x + 6.0f, nMin.y + (nodeSize.y - textSz.y) * 0.5f };
            const ImVec4 textClip{ coreMin.x + 2.0f, nMin.y + 2.0f, nMax.x - rightReserve, nMax.y - 2.0f };
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPos,
                          ImGui::GetColorU32(isAny ? pal.infoBlue : pal.textPrimary),
                          title, nullptr, 0.0f, &textClip);
        }
    };

    // Draw Any State pseudo-node
    drawNode(kAnyStateNodeId, TR("Any State", "Cualquier estado"), nullptr, true, false, false, false);

    // Draw all state nodes
    for (int i = 0; i < static_cast<int>(layer.states.size()); ++i)
    {
        const GraphState& node = layer.states[i];
        const char* badge = (node.sourceMode == StateSourceMode::BlendSpace1D)   ? "1D"
                            : (node.sourceMode == StateSourceMode::BlendSpace2D) ? "2D"
                                                                                 : nullptr;
        drawNode(i, node.name.c_str(), badge, false, liveState == i, i == selectedState, i == 0);
    }

    // Node dragging (single Undo snapshot on drag start, Mark() on release)
    if (ui.draggingNode != -2)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))
            {
                const float dx = io.MouseDelta.x / ui.zoom;
                const float dy = io.MouseDelta.y / ui.zoom;

                if (ui.draggingNode == kAnyStateNodeId)
                {
                    ui.anyStatePos.x += dx;
                    ui.anyStatePos.y += dy;
                }
                else if (ui.draggingNode >= 0 && ui.draggingNode < static_cast<int>(layer.states.size()))
                {
                    if (!ui.dragUndoPushed)
                    {
                        pushUndo();
                        ui.dragUndoPushed = true;
                    }

                    layer.states[ui.draggingNode].x += dx;
                    layer.states[ui.draggingNode].y += dy;
                    ui.dragMoved = true;
                }
            }
        }
        else
        {
            if (ui.dragMoved && ui.draggingNode >= 0)
            {
                markDirty();
            }

            ui.draggingNode = -2;
            ui.dragUndoPushed = false;
            ui.dragMoved = false;
        }
    }

    // --- LAYER 4: Active drag-to-connect / context-menu preview wire ---
    if (ui.connecting && ui.connectFromNode != -2)
    {
        const auto [fMin, fMax] = nodeRect(ui.connectFromNode);
        const ImVec2 endPt = io.MousePos;

        if (!ui.connectFromContextMenu &&
            std::hypot(endPt.x - ui.connectStartMouse.x, endPt.y - ui.connectStartMouse.y) > 16.0f)
        {
            ui.connectDraggedAway = true;
        }

        const EdgeAnchor startAnchor = IntersectRectEdge(fMin, fMax, endPt);
        const float dist = std::hypot(endPt.x - startAnchor.point.x, endPt.y - startAnchor.point.y);
        const float handleLen = std::clamp(dist * 0.35f, 24.0f * ui.zoom, 84.0f * ui.zoom);
        const ImVec2 c1{
            startAnchor.point.x + startAnchor.normal.x * handleLen,
            startAnchor.point.y + startAnchor.normal.y * handleLen
        };
        const ImVec2 c2{
            endPt.x - startAnchor.normal.x * handleLen * 0.4f,
            endPt.y - startAnchor.normal.y * handleLen * 0.4f
        };
        draw->AddBezierCubic(startAnchor.point, c1, c2, endPt, ImGui::GetColorU32(pal.accentHover), 2.4f, 20);

        const ImVec2 tipTan = EvalCubicBezierTangent(startAnchor.point, c1, c2, endPt, 0.98f);
        const float angle = std::atan2(tipTan.y, tipTan.x);
        const float arrowLen = 9.0f * ui.zoom;
        draw->AddTriangleFilled(
            endPt,
            { endPt.x - std::cos(angle - 0.45f) * arrowLen, endPt.y - std::sin(angle - 0.45f) * arrowLen },
            { endPt.x - std::cos(angle + 0.45f) * arrowLen, endPt.y - std::sin(angle + 0.45f) * arrowLen },
            ImGui::GetColorU32(pal.accentHover));

        if (!ui.connectFromContextMenu && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            const bool validTarget = hoveredTargetState >= 0 &&
                                     hoveredTargetState < static_cast<int>(layer.states.size()) &&
                                     (hoveredTargetState != ui.connectFromNode || ui.connectDraggedAway);

            if (validTarget)
            {
                pushUndo();
                GraphTransition link;
                link.to = hoveredTargetState;

                if (ui.connectFromNode == kAnyStateNodeId)
                {
                    link.from = 0;
                    link.fromState = "*";
                    link.comparison = 0;
                    link.threshold = 0.5f;
                }
                else
                {
                    link.from = ui.connectFromNode;
                    link.comparison = 3;
                }

                layer.transitions.push_back(link);
                ui.selectedTransition = static_cast<int>(layer.transitions.size()) - 1;
                markDirty();
            }

            ui.connecting = false;
            ui.connectFromNode = -2;
            ui.connectDraggedAway = false;
        }
    }

    // --- LAYER 5: Post-node overlay pass for transition condition pills (never clipped by nodes) ---
    for (const ComputedTransition& ct : computedTransitions)
    {
        const bool pillHovered = (hitKind == HitKind::Pill && hitId == ct.index);
        draw->AddRectFilled(ct.pillMin, ct.pillMax,
                            ImGui::GetColorU32(ct.isSelected ? pal.accentSoft : pal.bgCardHeader), 4.0f);
        draw->AddRect(ct.pillMin, ct.pillMax,
                      ImGui::GetColorU32(ct.isSelected  ? pal.accentBorder
                                         : pillHovered  ? pal.accentHover
                                                        : pal.borderSubtle),
                      4.0f, 0, 1.0f);
        draw->AddText({ ct.pillMin.x + 6.0f, ct.pillMin.y + 3.0f },
                      ImGui::GetColorU32(ct.isSelected ? pal.textPrimary : pal.textSecondary),
                      ct.summary.c_str());
    }

    // --- LAYER 6: Subtle bottom-right translucent hint overlay ---
    {
        const char* hint = TR("MMB/Alt pan · Wheel zoom · Drag border to link · F frame",
                              "Central/Alt pan · Rueda zoom · Arrastra borde para enlazar · F encuadrar");
        const ImVec2 hSz = ImGui::CalcTextSize(hint);
        const float padX = 8.0f;
        const float padY = 4.0f;
        const ImVec2 hMax{ canvasMax.x - 10.0f, canvasMax.y - 10.0f };
        const ImVec2 hMin{ std::max(canvasPos.x + 10.0f, hMax.x - hSz.x - padX * 2.0f),
                           hMax.y - hSz.y - padY * 2.0f };
        ImVec4 bg = pal.bgCardHeader;
        bg.w = 0.78f;
        draw->AddRectFilled(hMin, hMax, ImGui::GetColorU32(bg), 4.0f);
        draw->AddRect(hMin, hMax, ImGui::GetColorU32(pal.borderSubtle), 4.0f);
        const ImVec4 clipRect{ hMin.x + padX, hMin.y, hMax.x - padX, hMax.y };
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), { hMin.x + padX, hMin.y + padY },
                      ImGui::GetColorU32(pal.textMuted), hint, nullptr, 0.0f, &clipRect);
    }

    draw->AddRect(canvasPos, canvasMax, ImGui::GetColorU32(pal.borderSubtle), pal.rounding, 0, 1.0f);
    draw->PopClipRect();

    // Context Menus
    if (ImGui::BeginPopup("##GraphCanvasCtx"))
    {
        if (ImGui::MenuItem(TR("Add State Here", "Añadir estado aquí")))
        {
            const std::vector<std::string> existing = CollectStateNames(layer);
            pushUndo();
            GraphState next;
            next.name = MakeUniqueName("State", existing);
            next.x = ui.contextClickWorld.x - kNodeWidth * 0.5f;
            next.y = ui.contextClickWorld.y - kNodeHeight * 0.5f;
            selectedState = static_cast<int>(layer.states.size());
            ui.selectedTransition = -1;
            layer.states.push_back(next);
            markDirty();
        }

        if (ImGui::MenuItem(TR("Frame All", "Encuadrar todo"), "F"))
        {
            FrameAllNodes(layer, ui, canvasSize);
        }

        if (ImGui::MenuItem(TR("Reset View", "Restablecer vista")))
        {
            ui.pan = { 24.0f, 24.0f };
            ui.zoom = 1.0f;
        }

        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("##GraphNodeCtx"))
    {
        const int idx = ui.contextNodeId;
        const bool valid = (idx >= 0 && idx < static_cast<int>(layer.states.size()));

        if (ImGui::MenuItem(TR("Make Transition", "Crear transición"), nullptr, false, valid))
        {
            ui.connecting = true;
            ui.connectFromNode = idx;
            ui.connectFromContextMenu = true;
            ui.connectDraggedAway = true;
        }

        if (ImGui::MenuItem(TR("Set as Entry State", "Establecer como inicio"), nullptr, false, valid && idx > 0))
        {
            SetAsEntryState(layer, idx, selectedState, ui, pushUndo, markDirty);
        }

        if (ImGui::MenuItem(TR("Rename", "Renombrar"), "F2", false, valid))
        {
            BeginInlineRename(layer, idx, ui);
        }

        if (ImGui::MenuItem(TR("Duplicate", "Duplicar"), "Ctrl+D", false, valid))
        {
            DuplicateStateAt(layer, idx, selectedState, ui, pushUndo, markDirty);
        }

        ImGui::Separator();

        if (ImGui::MenuItem(TR("Delete", "Eliminar"), "Del", false, valid))
        {
            DeleteStateAt(layer, idx, selectedState, ui, notice, pushUndo, markDirty);
        }

        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("##GraphAnyStateCtx"))
    {
        if (ImGui::MenuItem(TR("Make Transition", "Crear transición")))
        {
            ui.connecting = true;
            ui.connectFromNode = kAnyStateNodeId;
            ui.connectFromContextMenu = true;
            ui.connectDraggedAway = true;
        }

        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("##GraphTransCtx"))
    {
        const int tidx = ui.contextTransitionIdx;
        const bool valid = (tidx >= 0 && tidx < static_cast<int>(layer.transitions.size()));
        const bool canReverse = valid && layer.transitions[tidx].fromState != "*" &&
                                layer.transitions[tidx].from != layer.transitions[tidx].to;

        if (ImGui::MenuItem(TR("Reverse Direction", "Invertir dirección"), nullptr, false, canReverse))
        {
            pushUndo();
            std::swap(layer.transitions[tidx].from, layer.transitions[tidx].to);
            markDirty();
        }

        if (ImGui::MenuItem(TR("Delete Transition", "Eliminar transición"), "Del", false, valid))
        {
            DeleteTransitionAt(layer, tidx, ui, pushUndo, markDirty);
        }

        ImGui::EndPopup();
    }

    // Reserve canvas region so ImGui layout stays clean (only when not inline-renaming, so InputText isn't overlapped)
    if (ui.renamingNode == -2)
    {
        ImGui::SetCursorScreenPos(canvasPos);
        ImGui::InvisibleButton("##GraphCanvasArea", canvasSize);
    }
}

} // namespace

void ResetGraphUi(const AnimationPanel* panel)
{
    GraphEditorState& ui = GraphUiFor(panel);
    ui = GraphEditorState{};
    ui.needsAutoFrame = true;
}

void AnimationPanel::DrawGraph(Editor& editor, const SkinnedModelAsset& asset)
{
    if (document.layers.empty())
    {
        GraphLayer base;
        base.states.push_back({ "Idle", "" });
        document.layers.push_back(base);
    }

    selectedLayer = std::clamp(selectedLayer, 0, static_cast<int>(document.layers.size()) - 1);
    GraphEditorState& ui = GraphUiFor(this);
    auto pushUndo = [this]() { PushUndoSnapshot(); };
    auto markDirty = [this]() { Mark(); };

    DrawGraphToolbar(document, selectedLayer, selectedState, ui, pushUndo, markDirty);

    std::vector<std::string> parameters;

    for (const GraphParameter& param : document.parameters)
    {
        parameters.push_back(param.name);
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float inspectorW = std::clamp(avail.x * 0.34f, 260.0f, 360.0f);

    // Left inspector column (Parameters, Layer Settings, Bone Mask Tree, Selected State, Transitions)
    ImGui::BeginChild("##GraphInspector", { inspectorW, 0.0f }, ImGuiChildFlags_Borders);
    ImGui::PushItemWidth(-108.0f);
    DrawLayerInspector(document, playback, graphReady, selectedLayer, selectedState, notice, asset, ui, pushUndo,
                       markDirty);

    if (selectedLayer >= 0 && selectedLayer < static_cast<int>(document.layers.size()))
    {
        GraphLayer& layer = document.layers[selectedLayer];
        DrawStateInspector(editor.assets, asset, layer, selectedState, parameters, playback, graphReady, ui, notice,
                           pushUndo, markDirty);
        DrawTransitionInspector(layer, selectedState, parameters, ui, pushUndo, markDirty);
    }

    ImGui::PopItemWidth();
    ImGui::EndChild();

    ImGui::SameLine();

    // Center full-canvas pan/zoom node graph
    ImGui::BeginChild("##GraphCanvasHost", { 0.0f, 0.0f }, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (selectedLayer >= 0 && selectedLayer < static_cast<int>(document.layers.size()))
    {
        DrawGraphCanvas(document.layers[selectedLayer], selectedState, selectedLayer, playback, graphReady, ui, notice,
                        pushUndo, markDirty);
    }

    ImGui::EndChild();
}
