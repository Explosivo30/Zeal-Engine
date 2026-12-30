#pragma once
#include "EditorPanel.h"
#include "../Editor.h"
#include "../EditorPreferences.h"
#include "../RebelUI.h"
#include "AnimationStudio.h"
#include <imgui.h>
#include <gtc/type_ptr.hpp>
#include <gtc/matrix_transform.hpp>
#include <gtc/quaternion.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

using ZealUI::TR;

namespace AnimationWidgets
{

inline bool ContainsCaseInsensitive(const std::string& haystack, const std::string& needle)
{
    if (needle.empty())
    {
        return true;
    }

    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](unsigned char a, unsigned char b)
        {
            return std::tolower(a) == std::tolower(b);
        });

    return it != haystack.end();
}

inline bool EditName(const char* label, std::string& value, bool commitOnly = false)
{
    char buffer[192]{};
    std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());

    if (!commitOnly)
    {
        if (!ImGui::InputText(label, buffer, sizeof(buffer)))
        {
            return false;
        }

        value = buffer;
        return true;
    }

    const bool enterPressed = ImGui::InputText(label, buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);

    if (enterPressed || ImGui::IsItemDeactivatedAfterEdit())
    {
        value = buffer;
        return true;
    }

    return false;
}

inline bool Choose(const char* label, std::string& value, const std::vector<std::string>& choices,
                   bool optional = true)
{
    bool changed = false;

    if (ImGui::BeginCombo(label, value.empty() ? TR("None", "Ninguno") : value.c_str()))
    {
        if (optional && ImGui::Selectable(TR("None", "Ninguno"), value.empty()))
        {
            value.clear();
            changed = true;
        }

        for (const std::string& choice : choices)
        {
            if (ImGui::Selectable(choice.c_str(), choice == value))
            {
                value = choice;
                changed = true;
            }
        }

        ImGui::EndCombo();
    }

    return changed;
}

inline bool ChooseAsset(AssetManager& assets, const char* label, AssetKind kind, std::string& key)
{
    std::vector<std::string> paths;

    for (const AssetEntry& entry : assets.Entries())
    {
        if (entry.kind == kind)
        {
            paths.push_back(entry.key);
        }
    }

    std::string value = key.empty() ? "" : assets.ResolveKey(key);

    if (!Choose(label, value, paths))
    {
        return false;
    }

    key = value.empty() ? "" : assets.GuidFor(value);

    if (key.empty())
    {
        key = value;
    }

    return true;
}

inline bool AnimationButton(const char* en, const char* es, bool enabled = true,
                            RebelUI::Kind kind = RebelUI::Kind::Secondary,
                            bool selected = false,
                            RebelUI::Icon icon = RebelUI::Icon::None,
                            ImVec2 size = {})
{
    ImGui::BeginDisabled(!enabled);
    const bool clicked = RebelUI::Button(TR(en, es), size, kind, selected, icon);
    ImGui::EndDisabled();
    return clicked;
}

} // namespace AnimationWidgets

enum class AnimationGizmoTool
{
    Translate = 0,
    Rotate = 1
};

class AnimationPanel final : public EditorPanel
{
  public:
    AnimationPanel()
    {
        open = false;
    }

    const char* Id() const override
    {
        return "Animation";
    }

    const char* Name() const override
    {
        return TR("Animation Studio", "Estudio de animación");
    }

    void Draw(Editor& editor, float dt) override;

    bool PrepareClose(Editor& editor) override
    {
        Stop(editor);

        if (dirty)
        {
            Request(0, "@close");
            return false;
        }

        preview.reset();
        return true;
    }

    void SetSeparateWindow(bool enabled)
    {
        separateWindow = enabled;
        moveWindow = true;
    }

    ImGuiID ViewportId() const
    {
        return viewportId;
    }

    int CurrentFrame() const
    {
        return int(std::round(cursor * document.clip.fps));
    }

    void SeekFrame(int frame)
    {
        cursor = std::clamp(float(frame) / document.clip.fps, 0.f, document.clip.duration);
    }

    void SetSceneReference(bool enabled)
    {
        sceneView = enabled && (actorId != 0);
        palettes.clear();

        if (preview)
        {
            preview->InvalidateHiZ();
        }
    }

    void Request(uint32_t id, const std::string& reference)
    {
        open = true;
        focus = true;
        pendingId = id;
        pendingKey = reference;
        promptError.clear();
        saveExtension.clear();

        if (reference == "@new")
        {
            clipName.clear();
        }

        request = true;
    }

    void PushUndoSnapshot();

  private:
    uint32_t actorId = 0;
    uint32_t previewActorId = 0;
    uint32_t pendingId = 0;
    ImGuiID viewportId = 0;

    bool separateWindow = false;
    bool moveWindow = false;
    bool focus = false;
    bool request = false;
    bool dirty = false;
    bool playing = false;
    bool loop = true;
    bool sceneView = false;
    bool showSaved = false;
    bool showPole = false;
    bool showControls = true;
    bool showOnionSkin = false;
    bool showGraphPreview = true;
    bool editingGraph = false;
    bool gesture = false;
    bool changed = false;
    bool gizmoLocal = true;
    bool viewportOrbiting = false;
    bool viewportPanning = false;

    AnimationGizmoTool gizmoTool = AnimationGizmoTool::Translate;

    int selectedControl = 0;
    int selectedLayer = 0;
    int selectedState = 0;
    int selectedKey = -1;
    int savedUndoDepth = 0;

    float cursor = 0.0f;
    float zoom = 1.0f;
    float timelineHeight = 255.0f;
    float previewTime = -1.0f;

    std::string pendingKey;
    std::string resource;
    std::string notice;
    std::string track;
    std::string newName;
    std::string saveExtension;
    std::string expressionName = "Expression";
    std::string rigProfile;
    std::string faceProfile;
    std::string filter;
    std::string faceFilter;
    std::string clipName;
    std::string promptError;
    std::string previewVoice;

    AnimationDocument document;
    AnimationPose pose;
    AnimationPlayback playback;
    AnimationValues preservedPlaybackValues;
    bool restorePlaybackValues = false;
    bool graphReady = false;

    std::vector<AnimationDocument> undo;
    std::vector<AnimationDocument> redo;
    AnimationDocument gestureStart;

    std::unique_ptr<Renderer> preview;
    Scene environment;
    Scene isolated;
    EditorCamera camera;
    glm::vec3 focusPoint{};
    std::vector<std::string> boneNames;
    std::vector<glm::vec3> cachedBindPositions;
    const SkinnedModelAsset* cachedBindAsset = nullptr;
    std::unordered_map<uint32_t, std::vector<glm::mat4>> palettes;

    void PerformUndo(Editor& editor);

    void PerformRedo(Editor& editor);

    void Load(Editor&, uint32_t, const std::string&);

    void Save(Editor&, const SkinnedModelAsset&, const std::string&, bool);

    void Assign(Editor&, const std::string&);

    bool DrawDocumentPrompt(Editor&);

    void DrawToolbar(Editor&, const SkinnedModelAsset&);

    void DrawControls(Editor&, const SkinnedModelAsset&);

    void DrawRigTab(Editor&, const SkinnedModelAsset&);

    void DrawFaceTab(Editor&, const SkinnedModelAsset&);

    void DrawVoiceTab(Editor&, const SkinnedModelAsset&);

    void DrawTimeline(Editor&, const SkinnedModelAsset&);

    void DrawGraph(Editor&, const SkinnedModelAsset&);

    void DrawPreview(Editor&, const SkinnedModelAsset&, ImVec2);

    void StepPlayback(Editor&, const SkinnedModelAsset&, float);

    void DrawTransportBar(Editor&, const SkinnedModelAsset&);

    void Transport(Editor&, const SkinnedModelAsset&, float);

    void Stop(Editor& editor)
    {
        playing = false;
        previewVoice.clear();
        previewTime = -1.0f;
        editor.audioEngine.StopDialoguePreview();
    }

    void FrameCharacter(const SkinnedModelAsset& asset);

    void SelectTrack(const std::string& path)
    {
        if (track != path)
        {
            track = path;
            selectedKey = -1;

            for (size_t i = 0; i < document.rig.controls.size(); ++i)
            {
                const RigControl& control = document.rig.controls[i];

                if (path == control.name || (!control.effector.empty() && path.rfind(control.name + ".", 0) == 0))
                {
                    selectedControl = static_cast<int>(i);
                    break;
                }
            }
        }
    }

    void Mark()
    {
        changed = true;
        dirty = true;
        graphReady = false;
        showSaved = false;
    }

    void Snapshot(Editor& editor)
    {
        environment = editor.scene;
        isolated = environment;

        for (GameObject& obj : isolated.objects)
        {
            if (actorId == 0 || obj.id != actorId)
            {
                obj.mesh.clear();
                obj.skinnedMesh.reset();
                obj.decal.reset();
            }
        }

        if (actorId != 0)
        {
            previewActorId = actorId;
        }
        else if (!document.model.empty())
        {
            sceneView = false;
            GameObject previewObj;
            previewObj.name = std::filesystem::path(editor.assets.ResolveKey(document.model)).stem().string();
            if (previewObj.name.empty())
            {
                previewObj.name = "Preview";
            }
            previewObj.mesh.clear();
            previewObj.skinnedMesh.emplace();
            previewObj.skinnedMesh->modelAsset = document.model;
            previewActorId = isolated.Add(std::move(previewObj));
        }
        else
        {
            previewActorId = 0;
        }
    }
};

void ResetGraphUi(const AnimationPanel* panel);
void ResetTimelineUi(const AnimationPanel* panel);
