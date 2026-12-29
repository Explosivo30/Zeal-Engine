#include "AnimationPanel.h"

#include <unordered_map>

using namespace AnimationWidgets;

namespace
{

struct PoseLibraryUiState
{
    std::string poseName = "Pose 1";
    std::string posePath = "Assets/Animations/Pose 1.zealpose";
    bool posePathEdited = false;
    float blendWeight = 1.0f;
    bool hasClipboard = false;
    RigPose clipboard;
};

std::string DefaultPosePath(const std::string& name)
{
    std::string clean;
    clean.reserve(name.size());

    for (char ch : name)
    {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|')
        {
            clean.push_back('_');
        }
        else
        {
            clean.push_back(ch);
        }
    }

    while (!clean.empty() && (clean.front() == ' ' || clean.front() == '.'))
    {
        clean.erase(clean.begin());
    }

    while (!clean.empty() && (clean.back() == ' ' || clean.back() == '.'))
    {
        clean.pop_back();
    }

    if (clean.empty())
    {
        clean = "Pose";
    }

    return "Assets/Animations/" + clean + ".zealpose";
}

PoseLibraryUiState& PoseUiFor(const AnimationPanel* panel)
{
    static std::unordered_map<const AnimationPanel*, PoseLibraryUiState> states;
    return states[panel];
}

} // namespace

void AnimationPanel::DrawControls(Editor& editor, const SkinnedModelAsset& asset)
{
    StudioClip& clip = document.clip;
    ImGui::PushItemWidth(-96.0f);

    if (RebelUI::BeginComponentCard("ClipSettings", TR("Clip Settings", "Ajustes del clip"),
                                    RebelUI::Icon::Scene, nullptr, true).open)
    {
        if (ImGui::BeginCombo(TR("Base clip", "Clip base"),
                              clip.source.empty() ? TR("Rest pose", "Reposo") : clip.source.c_str()))
        {
            if (ImGui::Selectable(TR("Rest pose", "Reposo"), clip.source.empty()))
            {
                clip.source.clear();
                clip.events.clear();
                Mark();
            }

            for (const AnimationClipAsset& source : asset.clips)
            {
                if (ImGui::Selectable(source.name.c_str(), source.name == clip.source))
                {
                    clip.source = source.name;
                    clip.duration = std::max(0.1f, source.duration);
                    clip.events = source.events;
                    cursor = 0.0f;
                    Mark();
                }
            }

            ImGui::EndCombo();
        }

        if (ImGui::DragFloat(TR("Duration", "Duración"), &clip.duration, 0.01f, 0.01f, 3600.0f, "%.2f s",
                             ImGuiSliderFlags_AlwaysClamp))
        {
            Mark();
        }

        if (ImGui::SliderInt("FPS", &clip.fps, 1, 120))
        {
            Mark();
        }

        RebelUI::EndComponentCard();
    }

    if (ImGui::BeginTabBar("##tools"))
    {
        if (ImGui::BeginTabItem(TR("Rig", "Rig")))
        {
            DrawRigTab(editor, asset);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem(TR("Face", "Cara")))
        {
            DrawFaceTab(editor, asset);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem(TR("Voice", "Voz")))
        {
            DrawVoiceTab(editor, asset);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::PopItemWidth();
}

void AnimationPanel::DrawRigTab(Editor& editor, const SkinnedModelAsset& asset)
{
    const auto pal = ZealUI::BuildPalette();
    AnimationRig& rig = document.rig;
    StudioClip& clip = document.clip;

    if (RebelUI::BeginComponentCard("RigControlsList", TR("Rig Controls", "Controles del rig"),
                                    RebelUI::Icon::Transform, nullptr, true).open)
    {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float halfW = std::max(80.0f, (ImGui::GetContentRegionAvail().x - spacing) * 0.5f);

        if (AnimationButton("Add control", "Nuevo control", true, RebelUI::Kind::Primary, false, RebelUI::Icon::Plus,
                            {halfW, 0.0f}))
        {
            RigControl control;
            control.name = "Control " + std::to_string(rig.controls.size() + 1);
            selectedControl = int(rig.controls.size());
            rig.controls.push_back(control);
            filter.clear();
            Mark();
        }

        ImGui::SameLine();

        if (AnimationButton("Save rig", "Guardar rig", true, RebelUI::Kind::Secondary, false, RebelUI::Icon::Save,
                            {halfW, 0.0f}))
        {
            saveExtension = ".zealrig";
        }

        if (ChooseAsset(editor.assets, TR("Load rig", "Cargar rig"), AssetKind::ControlRig, rigProfile) &&
            !rigProfile.empty())
        {
            try
            {
                document.rig = AnimationDocument::Load(editor.assets.Path(rigProfile)).rig;
                Mark();
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }
        }

        EditName(TR("Search", "Buscar"), filter);

        const float listHeight = std::clamp(float(rig.controls.size()) * 22.0f + 12.0f, 68.0f, 130.0f);
        ImGui::BeginChild("##list", {0.0f, listHeight}, ImGuiChildFlags_Borders);

        for (int i = 0; i < int(rig.controls.size()); ++i)
        {
            RigControl& c = rig.controls[i];

            if (!ContainsCaseInsensitive(c.name, filter))
            {
                continue;
            }

            ImGui::PushID(i);

            if (ImGui::Selectable(c.name.c_str(), i == selectedControl))
            {
                selectedControl = i;
                SelectTrack(c.name + (c.effector.empty() ? "" : ".X"));
            }

            ImGui::PopID();
        }

        ImGui::EndChild();
        RebelUI::EndComponentCard();
    }

    if (rig.controls.empty())
    {
        return;
    }

    selectedControl = std::clamp(selectedControl, 0, int(rig.controls.size()) - 1);
    RigControl& control = rig.controls[selectedControl];

    if (RebelUI::BeginComponentCard("ActiveRigControl", control.name.c_str(),
                                    control.effector.empty() ? RebelUI::Icon::Rotate : RebelUI::Icon::Move,
                                    nullptr, true).open)
    {
        if (control.effector.empty())
        {
            float amount = clip.tracks.count(control.name) ? clip.tracks.at(control.name).Sample(cursor) : 0.0f;
            const bool adjusted = ImGui::SliderFloat(TR("Value", "Valor"), &amount, control.minimum, control.maximum);

            if (!control.bindings.empty())
            {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(pal.textSecondary, "%s", TR("Local gizmo", "Gizmo local"));
                ImGui::SameLine();
                RebelUI::ToggleSwitch("##FkGizmoLocal", &gizmoLocal);
            }

            if (adjusted || AnimationButton("Key value", "Insertar clave", true, RebelUI::Kind::Primary, false,
                                            RebelUI::Icon::Plus))
            {
                SelectTrack(control.name);
                clip.tracks[control.name].Set(cursor, amount);
                Mark();
            }
        }
        else
        {
            ImGui::TextColored(pal.textSecondary, "%s",
                               TR("Drag the handle in the view to key a pose.",
                                  "Arrastra el control en la vista para crear una clave."));

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(showPole ? pal.warnAmber : pal.textSecondary, "%s",
                               TR("Elbow / knee guide", "Guía de codo o rodilla"));
            ImGui::SameLine();
            RebelUI::ToggleSwitch("##ShowPole", &showPole);

            const int tip = asset.skeleton.FindBoneIndex(control.effector.c_str());

            if (tip >= 0 && asset.skeleton.bones[tip].parentIndex >= 0)
            {
                const std::string name =
                    showPole ? asset.skeleton.bones[asset.skeleton.bones[tip].parentIndex].name : control.effector;
                glm::vec3 position = ControlPosition(asset, pose, name);
                bool vecChanged = false;

                if (ImGui::BeginTable("##IkVec3Table", 2, ImGuiTableFlags_SizingStretchProp))
                {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
                    vecChanged = RebelUI::DrawVec3Row(showPole ? TR("Pole", "Polo") : TR("Target", "Objetivo"),
                                                      position, 0.0f, 0.005f);
                    ImGui::EndTable();
                }

                if (vecChanged || AnimationButton("Key target", "Fijar objetivo", true, RebelUI::Kind::Primary, false,
                                                  RebelUI::Icon::Plus))
                {
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        clip.tracks[control.name + (showPole ? ".Pole." : ".") + "XYZ"[axis]].Set(
                            cursor, position[axis]);
                    }

                    Mark();
                }

                ImGui::Spacing();

                const float snapSpacing = ImGui::GetStyle().ItemSpacing.x;
                const float snapHalfW = std::max(80.0f, (ImGui::GetContentRegionAvail().x - snapSpacing) * 0.5f);

                if (AnimationButton("FK -> IK Snap", "Ajustar FK -> IK", true, RebelUI::Kind::Secondary, false,
                                    RebelUI::Icon::Snap, {snapHalfW, 0.0f}))
                {
                    if (SnapIkToFk(document, asset, control.name, cursor))
                    {
                        notice = TR("Snapped IK target to FK pose.", "Objetivo IK ajustado a la pose FK.");
                        Mark();
                    }
                    else
                    {
                        notice = TR("Could not snap IK to FK.", "No se pudo ajustar IK a FK.");
                    }
                }

                ImGui::SameLine();

                if (AnimationButton("IK -> FK Snap", "Ajustar IK -> FK", true, RebelUI::Kind::Secondary, false,
                                    RebelUI::Icon::Snap, {snapHalfW, 0.0f}))
                {
                    if (SnapFkToIk(document, asset, control.name, cursor))
                    {
                        notice = TR("Snapped FK bones to IK pose.", "Huesos FK ajustados a la pose IK.");
                        Mark();
                    }
                    else
                    {
                        notice = TR("No matching FK controls for this chain.",
                                    "No hay controles FK compatibles para esta cadena.");
                    }
                }
            }
        }

        RebelUI::EndComponentCard();
    }

    if (RebelUI::BeginComponentCard("EditBindings", TR("Edit bindings", "Editar vínculos"),
                                    RebelUI::Icon::Settings, nullptr, false).open)
    {
        const std::string before = control.name;
        std::string proposed = before;

        if (EditName(TR("Control", "Control"), proposed, true) && proposed != before && !proposed.empty())
        {
            const bool used = std::any_of(
                rig.controls.begin(), rig.controls.end(),
                [&](const RigControl& other)
                {
                    return other.name == proposed;
                });

            if (used)
            {
                notice = TR("That control name is taken.", "Ese nombre de control ya está en uso.");
            }
            else
            {
                control.name = proposed;
            }
        }

        if (control.name != before)
        {
            for (const std::string suffix : {"", ".X", ".Y", ".Z", ".Pole.X", ".Pole.Y", ".Pole.Z"})
            {
                if (track == before + suffix)
                {
                    track = control.name + suffix;
                }

                auto node = clip.tracks.extract(before + suffix);

                if (node)
                {
                    node.key() = control.name + suffix;
                    clip.tracks.insert(std::move(node));
                }
            }

            for (auto& expression : rig.expressions)
            {
                auto item = expression.second.extract(before);

                if (item)
                {
                    item.key() = control.name;
                    expression.second.insert(std::move(item));
                }
            }

            if (rig.jaw == before)
            {
                rig.jaw = control.name;
            }

            Mark();
        }

        if (Choose(TR("IK tip", "Extremo IK"), control.effector, boneNames))
        {
            Mark();
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textSecondary, "%s", TR("Facial control", "Control facial"));
        ImGui::SameLine();

        if (RebelUI::ToggleSwitch("##FacialControl", &control.facial))
        {
            Mark();
        }

        if (ImGui::Combo(TR("Handle", "Marcador"), &control.handleShape,
                         TR("Circle\0Square\0Diamond\0", "Círculo\0Cuadrado\0Rombo\0")))
        {
            Mark();
        }

        if (ImGui::ColorEdit3(TR("Color", "Color"), control.handleColor.data(), ImGuiColorEditFlags_NoInputs))
        {
            Mark();
        }

        if (ImGui::SliderFloat(TR("Radius", "Radio"), &control.handleRadius, 2.0f, 30.0f, "%.0f px"))
        {
            Mark();
        }

        if (Choose(TR("Shape", "Forma"), control.shape, asset.shapeNames))
        {
            Mark();
        }

        if (ImGui::DragFloatRange2(TR("Limits", "Límites"), &control.minimum, &control.maximum, 0.05f, -1000.0f, 1000.0f))
        {
            Mark();
        }

        for (int i = 0; i < int(control.bindings.size()); ++i)
        {
            RigBinding& binding = control.bindings[i];
            ImGui::PushID(i);
            ImGui::Separator();

            if (Choose(TR("Bone", "Hueso"), binding.bone, boneNames, false))
            {
                Mark();
            }

            if (ImGui::Combo(TR("Axis", "Eje"), &binding.axis, "Rot X\0Rot Y\0Rot Z\0Pos X\0Pos Y\0Pos Z\0"))
            {
                Mark();
            }

            if (ImGui::DragFloat(TR("Gain", "Factor"), &binding.gain, 0.1f))
            {
                Mark();
            }

            const bool remove = RebelUI::IconButton("##UnlinkBone", RebelUI::Icon::Trash,
                                                    TR("Unlink bone", "Desvincular hueso"), {26.0f, 24.0f},
                                                    RebelUI::Kind::Destructive);
            ImGui::PopID();

            if (remove)
            {
                control.bindings.erase(control.bindings.begin() + i);
                Mark();
                break;
            }
        }

        ImGui::Spacing();

        const float bindSpacing = ImGui::GetStyle().ItemSpacing.x;
        const float bindHalfW = std::max(80.0f, (ImGui::GetContentRegionAvail().x - bindSpacing) * 0.5f);

        if (AnimationButton("Bind another bone", "Vincular hueso", !boneNames.empty(),
                            RebelUI::Kind::Secondary, false, RebelUI::Icon::Plus, {bindHalfW, 0.0f}))
        {
            control.bindings.push_back({boneNames.front(), 0, 45.0f});
            Mark();
        }

        ImGui::SameLine();

        if (AnimationButton("Remove control", "Quitar control", true, RebelUI::Kind::Destructive, false,
                            RebelUI::Icon::Trash, {bindHalfW, 0.0f}))
        {
            if (rig.jaw == control.name)
            {
                rig.jaw.clear();
            }

            rig.controls.erase(rig.controls.begin() + selectedControl);
            selectedControl = rig.controls.empty() ? 0 : std::clamp(selectedControl, 0, int(rig.controls.size()) - 1);
            Mark();
        }

        RebelUI::EndComponentCard();
    }

    // Pose Library card (Capture, Blend, Overwrite, Delete, Copy/Paste/Mirror, Save/Load .zealpose)
    PoseLibraryUiState& poseUi = PoseUiFor(this);

    if (RebelUI::BeginComponentCard("PoseLibrary", TR("Pose Library", "Biblioteca de poses"),
                                    RebelUI::Icon::Characters, nullptr, true).open)
    {
        const float poseSpacing = ImGui::GetStyle().ItemSpacing.x;
        const float poseThirdW = std::max(60.0f, (ImGui::GetContentRegionAvail().x - poseSpacing * 2.0f) / 3.0f);

        if (AnimationButton("Copy Pose", "Copiar", true, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Duplicate, {poseThirdW, 0.0f}))
        {
            poseUi.clipboard = CaptureRigPose(document, cursor, "Clipboard");
            poseUi.hasClipboard = true;
            notice = TR("Pose copied.", "Pose copiada.");
        }

        ImGui::SameLine();

        if (AnimationButton("Paste", "Pegar", poseUi.hasClipboard, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::None, {poseThirdW, 0.0f}))
        {
            ApplyRigPose(document, poseUi.clipboard, cursor, poseUi.blendWeight);
            notice = TR("Pose pasted.", "Pose pegada.");
            Mark();
        }

        ImGui::SameLine();

        if (AnimationButton("Mirror L/R", "Espejo", poseUi.hasClipboard, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::None, {poseThirdW, 0.0f}))
        {
            const RigPose mirrored = MirrorPose(rig, poseUi.clipboard);
            ApplyRigPose(document, mirrored, cursor, poseUi.blendWeight);
            notice = TR("Mirrored pose pasted.", "Pose espejada pegada.");
            Mark();
        }

        float blendPercent = poseUi.blendWeight * 100.0f;

        if (ImGui::SliderFloat(TR("Blend", "Mezcla"), &blendPercent, 0.0f, 100.0f, "%.0f%%"))
        {
            poseUi.blendWeight = std::clamp(blendPercent * 0.01f, 0.0f, 1.0f);
        }

        ImGui::Separator();

        if (EditName(TR("Pose name", "Nombre"), poseUi.poseName) && !poseUi.posePathEdited)
        {
            poseUi.posePath = DefaultPosePath(poseUi.poseName);
        }

        if (AnimationButton("Capture Pose", "Capturar pose", !poseUi.poseName.empty(), RebelUI::Kind::Primary, false,
                            RebelUI::Icon::Plus))
        {
            RigPose captured = CaptureRigPose(document, cursor, poseUi.poseName);
            auto existing = std::find_if(
                rig.poses.begin(), rig.poses.end(),
                [&](const RigPose& p)
                {
                    return p.name == poseUi.poseName;
                });

            if (existing != rig.poses.end())
            {
                *existing = std::move(captured);
                notice = TR("Pose updated.", "Pose actualizada.");
            }
            else
            {
                rig.poses.push_back(std::move(captured));
                notice = TR("Pose captured.", "Pose capturada.");
            }

            Mark();
        }

        if (!rig.poses.empty())
        {
            ImGui::Spacing();
            int deleteIndex = -1;

            for (int i = 0; i < int(rig.poses.size()); ++i)
            {
                RigPose& savedPose = rig.poses[i];
                ImGui::PushID(500 + i);

                const float availW = ImGui::GetContentRegionAvail().x;
                const float actionW = 112.0f;
                const float nameBtnW = std::max(72.0f, availW - actionW);

                if (RebelUI::Button(savedPose.name.c_str(), {nameBtnW, 24.0f}, RebelUI::Kind::Secondary))
                {
                    ApplyRigPose(document, savedPose, cursor, poseUi.blendWeight);
                    notice = TR("Applied pose: ", "Pose aplicada: ") + savedPose.name;
                    Mark();
                }

                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("%s", TR("Click to apply at current blend", "Clic para aplicar con la mezcla actual"));
                }

                ImGui::SameLine();

                if (RebelUI::Button("L/R##MirrorSaved", {36.0f, 24.0f}, RebelUI::Kind::Utility))
                {
                    const RigPose mirrored = MirrorPose(rig, savedPose);
                    ApplyRigPose(document, mirrored, cursor, poseUi.blendWeight);
                    notice = TR("Applied mirrored pose: ", "Pose espejada aplicada: ") + savedPose.name;
                    Mark();
                }

                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("%s", TR("Apply mirrored (L/R)", "Aplicar espejada (L/R)"));
                }

                ImGui::SameLine();

                if (RebelUI::IconButton("##OverwritePose", RebelUI::Icon::Save,
                                        TR("Overwrite pose with current frame", "Sobrescribir con el fotograma actual"),
                                        {24.0f, 24.0f}, RebelUI::Kind::Utility))
                {
                    savedPose = CaptureRigPose(document, cursor, savedPose.name);
                    notice = TR("Pose overwritten: ", "Pose sobrescrita: ") + savedPose.name;
                    Mark();
                }

                ImGui::SameLine();

                if (RebelUI::IconButton("##DeletePose", RebelUI::Icon::Trash,
                                        TR("Delete pose", "Eliminar pose"), {24.0f, 24.0f},
                                        RebelUI::Kind::Destructive))
                {
                    deleteIndex = i;
                }

                ImGui::PopID();
            }

            if (deleteIndex >= 0)
            {
                rig.poses.erase(rig.poses.begin() + deleteIndex);
                Mark();
            }
        }

        ImGui::Separator();

        if (EditName(TR("Pose file", "Archivo"), poseUi.posePath))
        {
            poseUi.posePathEdited = !poseUi.posePath.empty();

            if (!poseUi.posePathEdited)
            {
                poseUi.posePath = DefaultPosePath(poseUi.poseName);
            }
        }

        const float poseFileHalfW = std::max(80.0f, (ImGui::GetContentRegionAvail().x - poseSpacing) * 0.5f);

        if (AnimationButton("Save .zealpose", "Guardar pose", !poseUi.posePath.empty(),
                            RebelUI::Kind::Secondary, false, RebelUI::Icon::Save, {poseFileHalfW, 0.0f}))
        {
            try
            {
                const RigPose toSave = CaptureRigPose(
                    document, cursor, poseUi.poseName.empty() ? "Pose" : poseUi.poseName);
                const std::filesystem::path dest = editor.assets.Path(poseUi.posePath);
                std::filesystem::create_directories(dest.parent_path());
                toSave.Save(dest);
                editor.assets.Scan();
                notice = TR("Saved pose: ", "Pose guardada: ") + poseUi.posePath;
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }
        }

        ImGui::SameLine();

        if (AnimationButton("Load .zealpose", "Cargar pose", !poseUi.posePath.empty(),
                            RebelUI::Kind::Secondary, false, RebelUI::Icon::Folder, {poseFileHalfW, 0.0f}))
        {
            try
            {
                RigPose loaded = RigPose::Load(editor.assets.Path(poseUi.posePath));

                if (loaded.name.empty())
                {
                    loaded.name = std::filesystem::path(poseUi.posePath).stem().string();
                }

                auto existing = std::find_if(
                    rig.poses.begin(), rig.poses.end(),
                    [&](const RigPose& p)
                    {
                        return p.name == loaded.name;
                    });

                if (existing != rig.poses.end())
                {
                    *existing = loaded;
                }
                else
                {
                    rig.poses.push_back(loaded);
                }

                notice = TR("Loaded pose into library: ", "Pose cargada en la biblioteca: ") + loaded.name;
                Mark();
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }
        }

        RebelUI::EndComponentCard();
    }
}

void AnimationPanel::DrawFaceTab(Editor& editor, const SkinnedModelAsset&)
{
    AnimationRig& rig = document.rig;
    StudioClip& clip = document.clip;

    auto captureCurrentFacialValues = [&]() -> AnimationValues
    {
        AnimationValues values;

        for (const auto& item : rig.expressions)
        {
            const std::string name = "Expression/" + item.first;

            if (clip.tracks.count(name))
            {
                for (const auto& entry : item.second)
                {
                    values[entry.first] += entry.second * clip.tracks[name].Sample(cursor);
                }
            }
        }

        for (const RigControl& c : rig.controls)
        {
            if (c.facial || !c.shape.empty() || c.name == rig.jaw)
            {
                if (clip.tracks.count(c.name))
                {
                    values[c.name] = clip.tracks[c.name].Sample(cursor);
                }
            }
        }

        return values;
    };

    if (RebelUI::BeginComponentCard("FaceExpressions", TR("Expressions", "Expresiones"),
                                    RebelUI::Icon::Characters, nullptr, true).open)
    {
        const float faceSpacing = ImGui::GetStyle().ItemSpacing.x;
        const float faceHalfW = std::max(80.0f, (ImGui::GetContentRegionAvail().x - faceSpacing) * 0.5f);

        if (AnimationButton("Neutral", "Neutra", true, RebelUI::Kind::Secondary, false, RebelUI::Icon::Refresh,
                            {faceHalfW, 0.0f}))
        {
            for (const auto& item : rig.expressions)
            {
                clip.tracks["Expression/" + item.first].Set(cursor, 0.0f);
            }

            for (const RigControl& c : rig.controls)
            {
                if (c.facial || !c.shape.empty() || c.name == rig.jaw)
                {
                    if (clip.tracks.count(c.name))
                    {
                        clip.tracks[c.name].Set(cursor, 0.0f);
                    }
                }
            }

            Mark();
        }

        ImGui::SameLine();

        if (AnimationButton("Save library", "Guardar biblioteca", true, RebelUI::Kind::Secondary, false,
                            RebelUI::Icon::Save, {faceHalfW, 0.0f}))
        {
            saveExtension = ".zealface";
        }

        if (ChooseAsset(editor.assets, TR("Library", "Biblioteca"), AssetKind::Expressions, faceProfile) &&
            !faceProfile.empty())
        {
            try
            {
                rig.expressions = AnimationDocument::Load(editor.assets.Path(faceProfile)).rig.expressions;
                Mark();
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }
        }

        EditName(TR("Search", "Buscar"), faceFilter);
        ImGui::Spacing();

        std::string expressionToDelete;

        for (const auto& expression : rig.expressions)
        {
            if (!ContainsCaseInsensitive(expression.first, faceFilter))
            {
                continue;
            }

            ImGui::PushID(expression.first.c_str());
            const std::string path = "Expression/" + expression.first;
            float value = clip.tracks.count(path) ? clip.tracks[path].Sample(cursor) : 0.0f;

            const float availW = ImGui::GetContentRegionAvail().x;
            const float buttonsW = 58.0f;
            const float sliderW = std::max(72.0f, availW - buttonsW - 6.0f);

            ImGui::SetNextItemWidth(sliderW);

            if (ImGui::SliderFloat("##ExprWeight", &value, 0.0f, 1.0f,
                                   (expression.first + ": %.2f").c_str()))
            {
                clip.tracks[path].Set(cursor, value);
                SelectTrack(path);
                Mark();
            }

            ImGui::SameLine();

            if (RebelUI::IconButton("##OverwriteExpr", RebelUI::Icon::Save,
                                    TR("Overwrite with current pose", "Sobrescribir con la pose actual"),
                                    {24.0f, 22.0f}, RebelUI::Kind::Utility))
            {
                AnimationValues values = captureCurrentFacialValues();

                if (values.empty())
                {
                    notice = TR("Adjust a facial control first.", "Ajusta primero un control facial.");
                }
                else
                {
                    rig.expressions[expression.first] = std::move(values);
                    notice = TR("Expression updated.", "Expresión actualizada.");
                    Mark();
                }
            }

            ImGui::SameLine();

            if (RebelUI::IconButton("##DeleteExpr", RebelUI::Icon::Trash,
                                    TR("Delete expression", "Eliminar expresión"), {24.0f, 22.0f},
                                    RebelUI::Kind::Destructive))
            {
                expressionToDelete = expression.first;
            }

            ImGui::PopID();
        }

        if (!expressionToDelete.empty())
        {
            rig.expressions.erase(expressionToDelete);
            clip.tracks.erase("Expression/" + expressionToDelete);

            if (track == "Expression/" + expressionToDelete)
            {
                track.clear();
            }

            Mark();
        }

        ImGui::Separator();
        EditName(TR("Name", "Nombre"), expressionName);

        const bool exists = rig.expressions.count(expressionName) > 0;
        const bool canCapture = !expressionName.empty();

        if (AnimationButton(exists ? "Overwrite expression" : "Capture expression",
                            exists ? "Sobrescribir expresión" : "Guardar expresión",
                            canCapture, RebelUI::Kind::Primary, false, RebelUI::Icon::Plus))
        {
            AnimationValues values = captureCurrentFacialValues();

            if (values.empty())
            {
                notice = TR("Adjust a facial control first.", "Ajusta primero un control facial.");
            }
            else
            {
                rig.expressions[expressionName] = std::move(values);
                Mark();
            }
        }

        RebelUI::EndComponentCard();
    }

    if (RebelUI::BeginComponentCard("IndividualFaceControls", TR("Individual controls", "Controles individuales"),
                                    RebelUI::Icon::Settings, nullptr, true).open)
    {
        for (const RigControl& c : rig.controls)
        {
            if (!c.facial && c.shape.empty() && c.name != rig.jaw)
            {
                continue;
            }

            if (!ContainsCaseInsensitive(c.name, faceFilter))
            {
                continue;
            }

            float value = clip.tracks.count(c.name) ? clip.tracks[c.name].Sample(cursor) : 0.0f;

            if (ImGui::SliderFloat(c.name.c_str(), &value, c.minimum, c.maximum))
            {
                clip.tracks[c.name].Set(cursor, value);
                SelectTrack(c.name);
                Mark();
            }
        }

        RebelUI::EndComponentCard();
    }
}

void AnimationPanel::DrawVoiceTab(Editor& editor, const SkinnedModelAsset&)
{
    const auto pal = ZealUI::BuildPalette();
    AnimationRig& rig = document.rig;
    StudioClip& clip = document.clip;

    if (RebelUI::BeginComponentCard("VoiceLipSync", TR("Dialogue & Lip-Sync", "Diálogo y Lip-Sync"),
                                    RebelUI::Icon::Play, nullptr, true).open)
    {
        std::vector<std::string> controls;

        for (const RigControl& c : rig.controls)
        {
            if (c.effector.empty())
            {
                controls.push_back(c.name);
            }
        }

        if (Choose(TR("Jaw", "Mandíbula"), rig.jaw, controls))
        {
            Mark();
        }

        const bool newVoice = ChooseAsset(editor.assets, TR("Audio", "Audio"), AssetKind::Audio, clip.voice);

        if (newVoice)
        {
            Stop(editor);
            clip.analysis.keys.clear();
            Mark();
        }

        if (AnimationButton("Auto Lip-Sync", "Auto Lip-Sync", !clip.voice.empty() && !rig.jaw.empty(),
                            RebelUI::Kind::Primary, false, RebelUI::Icon::Refresh) ||
            (newVoice && !clip.voice.empty()))
        {
            try
            {
                clip.analysis = AnalyzeDialogue(editor.assets.Path(clip.voice));

                if (!clip.analysis.keys.empty())
                {
                    clip.duration = std::max(clip.duration, clip.analysis.keys.back().time);
                }

                SelectTrack("@voice");
                Mark();
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }
        }

        if (rig.jaw.empty())
        {
            ImGui::TextColored(pal.warnAmber, "%s",
                               TR("Map mouth opening to a shape or bone in Rig.",
                                  "Vincula la apertura de boca a una forma o hueso en Rig."));
        }

        if (!clip.analysis.keys.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_PlotLines, pal.accent);
            ImGui::PushStyleColor(ImGuiCol_PlotLinesHovered, pal.accentHover);
            ImGui::PlotLines(TR("Opening", "Apertura"), &clip.analysis.keys.front().value,
                             int(clip.analysis.keys.size()), 0, nullptr, 0.0f, 1.0f, {0.0f, 52.0f}, sizeof(CurveKey));
            ImGui::PopStyleColor(2);

            float change = clip.corrections.Sample(cursor);

            if (ImGui::SliderFloat(TR("Correction", "Corrección"), &change, -1.0f, 1.0f))
            {
                clip.corrections.Set(cursor, change);
                SelectTrack("@voice");
                Mark();
            }

            if (AnimationButton("Edit corrections", "Editar correcciones"))
            {
                SelectTrack("@voice");
            }
        }

        RebelUI::EndComponentCard();
    }
}
