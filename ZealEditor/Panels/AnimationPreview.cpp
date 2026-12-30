#include "AnimationPanel.h"

using namespace AnimationWidgets;

void AnimationPanel::StepPlayback(Editor& editor, const SkinnedModelAsset& asset, float dt)
{
    StudioClip& clip = document.clip;

    if (editingGraph && !graphReady)
    {
        if (!previewVoice.empty())
        {
            Stop(editor);
        }

        try
        {
            playback.Initialize(document, asset, &editor.assets);

            if (restorePlaybackValues)
            {
                for (const auto& [paramName, paramValue] : preservedPlaybackValues)
                {
                    auto it = playback.values.find(paramName);

                    if (it != playback.values.end())
                    {
                        it->second = paramValue;
                    }
                }

                preservedPlaybackValues.clear();
                restorePlaybackValues = false;
            }

            graphReady = true;
            cursor = 0.0f;
        }
        catch (const std::exception& e)
        {
            notice = e.what();
            playing = false;
        }
    }

    const bool canPlay = !editingGraph || graphReady;
    const bool spaceToggle = editor.animationFocused && !ImGui::GetIO().WantTextInput &&
                             !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Space, false);

    if (spaceToggle && canPlay)
    {
        if (playing)
        {
            Stop(editor);
        }
        else
        {
            if (!editingGraph && cursor >= clip.duration)
            {
                cursor = 0.0f;
            }

            playing = true;

            if (!editingGraph && !clip.voice.empty() &&
                !editor.audioEngine.PreviewDialogue(editor.assets.Path(clip.voice), cursor))
            {
                notice = TR("Voice unavailable. Playing silently.", "Voz no disponible. Reproducción sin sonido.");
            }
        }
    }

    if (playing)
    {
        const float audioTime = editor.audioEngine.DialoguePosition();
        cursor = (!editingGraph && audioTime >= 0.0f) ? audioTime : (cursor + dt);

        if (!editingGraph && cursor >= clip.duration)
        {
            if (loop)
            {
                cursor = 0.0f;

                if (!clip.voice.empty())
                {
                    editor.audioEngine.PreviewDialogue(editor.assets.Path(clip.voice), 0.0f);
                }
            }
            else
            {
                cursor = clip.duration;
                Stop(editor);
            }
        }
    }

    if (editingGraph)
    {
        if (graphReady)
        {
            playback.Advance(asset, playing ? dt : 0.0f);

            if (playing && (previewVoice != playback.activeVoice || playback.voiceSample < previewTime))
            {
                editor.audioEngine.StopDialoguePreview();
                previewVoice = playback.activeVoice;

                if (!previewVoice.empty() &&
                    !editor.audioEngine.PreviewDialogue(editor.assets.Path(previewVoice), playback.voiceSample))
                {
                    notice = TR("Cannot preview this voice.", "No se puede reproducir esta voz.");
                }
            }

            previewTime = playback.voiceSample;
            pose = playback.result;
        }
        else
        {
            EvaluateAnimation(document, asset, 0.0f, pose);
        }
    }
    else
    {
        cursor = std::clamp(cursor, 0.0f, clip.duration);
        EvaluateAnimation(document, asset, cursor, pose, !showSaved);
    }
}

void AnimationPanel::DrawTransportBar(Editor& editor, const SkinnedModelAsset&)
{
    const auto pal = ZealUI::BuildPalette();
    StudioClip& clip = document.clip;
    const bool canPlay = !editingGraph || graphReady;
    const float btnH = 26.0f;

    ImGui::BeginDisabled(!canPlay);

    if (RebelUI::IconButton("##AnimPlay", playing ? RebelUI::Icon::Pause : RebelUI::Icon::Play,
                            playing ? TR("Pause (Space)", "Pausa (Espacio)") : TR("Play (Space)", "Reproducir (Espacio)"),
                            {32.0f, btnH}, playing ? RebelUI::Kind::Play : RebelUI::Kind::Secondary))
    {
        if (playing)
        {
            Stop(editor);
        }
        else
        {
            if (!editingGraph && cursor >= clip.duration)
            {
                cursor = 0.0f;
            }

            playing = true;

            if (!editingGraph && !clip.voice.empty() &&
                !editor.audioEngine.PreviewDialogue(editor.assets.Path(clip.voice), cursor))
            {
                notice = TR("Voice unavailable. Playing silently.", "Voz no disponible. Reproducción sin sonido.");
            }
        }
    }

    ImGui::EndDisabled();
    ImGui::SameLine();

    if (RebelUI::IconButton("##AnimStop", RebelUI::Icon::Stop, TR("Stop", "Detener"), {28.0f, btnH}))
    {
        Stop(editor);
        cursor = 0.0f;

        if (editingGraph)
        {
            graphReady = false;
        }
    }

    if (!editingGraph)
    {
        ImGui::SameLine();

        if (RebelUI::Button(TR("Loop", "Bucle"), {56.0f, btnH}, RebelUI::Kind::Toggle, loop))
        {
            loop = !loop;
        }
    }

    ImGui::SameLine();

    if (editingGraph)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(playing ? pal.playGreen : pal.textSecondary, "%.2f s", cursor);
    }
    else
    {
        int frame = int(std::round(cursor * clip.fps));
        const int maxFrame = std::max(1, int(std::ceil(clip.duration * clip.fps)));
        ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 108.0f));

        if (ImGui::SliderInt("##frame", &frame, 0, maxFrame, TR("Frame %d", "Fotograma %d")))
        {
            Stop(editor);
            cursor = std::min(clip.duration, float(frame) / clip.fps);
        }

        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(pal.textSecondary, "%.3f / %.2f s", cursor, clip.duration);
    }
}

void AnimationPanel::Transport(Editor& editor, const SkinnedModelAsset& asset, float dt)
{
    StepPlayback(editor, asset, dt);
    DrawTransportBar(editor, asset);
}

void AnimationPanel::DrawPreview(Editor& editor, const SkinnedModelAsset& asset, ImVec2 size)
{
    if (size.x < 20.0f || size.y < 20.0f)
    {
        return;
    }

    const auto pal = ZealUI::BuildPalette();

    if (!preview)
    {
        preview = std::make_unique<Renderer>(editor.engineRoot);
        preview->gpuHiZCulling = false;
        preview->gpuDrivenEnabled = false;
    }

    const bool useSceneRef = sceneView && (actorId != 0);
    const uint32_t targetActorId = useSceneRef ? actorId : previewActorId;
    Scene& scene = useSceneRef ? environment : isolated;
    GameObject* actor = scene.Find(targetActorId);

    if (!actor || !actor->skinnedMesh)
    {
        return;
    }

    std::vector<glm::mat4> globals;
    ComputeSkinMatrices(asset.skeleton, pose.bones, globals, palettes[targetActorId]);
    actor->skinnedMesh->morphWeights = pose.shapes;

    const float scale = ImGui::GetWindowViewport()->DpiScale;
    preview->Resize(int(size.x * scale), int(size.y * scale));
    preview->Draw(scene, editor.assets, camera, 0, true, &palettes);
    editor.studioGpuMs = preview->Stats().totalGpuMs;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Image(static_cast<ImTextureID>(preview->ColorTexture()), size, {0, 1}, {1, 0});

    const bool viewportHovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();

    // Standard viewport shortcuts (W Move/IK, E Rotate/FK, F Frame) — strictly gated on viewportHovered
    const bool allowViewportKeys = viewportHovered &&
                                   !io.WantTextInput && !io.KeyCtrl && !ImGui::IsAnyItemActive();

    if (allowViewportKeys)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_W, false))
        {
            gizmoTool = AnimationGizmoTool::Translate;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_E, false))
        {
            gizmoTool = AnimationGizmoTool::Rotate;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_F, false))
        {
            FrameCharacter(asset);
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* modeLabel = editingGraph ? TR("Graph Preview", "Vista de grafo")
                                         : TR("Viewport", "Vista 3D");
    ImVec4 modeColor = editingGraph ? (playing ? pal.playGreen : pal.textSecondary) : pal.textSecondary;
    bool handleClicked = false;

    if (!editingGraph)
    {
        const glm::mat4 world = scene.WorldMatrix(targetActorId);
        const glm::mat4 view = camera.View();
        const glm::mat4 projection = camera.Projection(size.x / size.y);
        const glm::mat4 mvp = projection * view * world;

        auto projectLocal = [&](const glm::vec3& localPos, ImVec2& outPos) -> bool
        {
            const glm::vec4 point = mvp * glm::vec4(localPos, 1.0f);

            if (point.w <= 0.0f)
            {
                return false;
            }

            outPos = ImVec2(origin.x + (1.0f + point.x / point.w) * size.x * 0.5f,
                            origin.y + (1.0f - point.y / point.w) * size.y * 0.5f);
            return true;
        };

        auto projectBone = [&](int boneIdx, ImVec2& outPos) -> bool
        {
            if (boneIdx < 0 || size_t(boneIdx) >= globals.size())
            {
                return false;
            }

            if (!projectLocal(glm::vec3(globals[boneIdx][3]), outPos))
            {
                return false;
            }

            return outPos.x >= origin.x && outPos.y >= origin.y &&
                   outPos.x <= origin.x + size.x && outPos.y <= origin.y + size.y;
        };

        // Onion Skinning: project adjacent frames (-2, -1 in infoBlue; +1, +2 in warnAmber)
        if (showOnionSkin && !asset.skeleton.bones.empty() && document.clip.duration > 0.0f)
        {
            if (cachedBindAsset != &asset || cachedBindPositions.size() != asset.skeleton.bones.size())
            {
                cachedBindAsset = &asset;
                cachedBindPositions.resize(asset.skeleton.bones.size());

                for (size_t b = 0; b < asset.skeleton.bones.size(); ++b)
                {
                    cachedBindPositions[b] = glm::vec3(glm::inverse(asset.skeleton.bones[b].inverseBindMatrix)[3]);
                }
            }

            draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);

            const float step = 1.0f / float(std::max(1, document.clip.fps));
            const int offsets[4] = {-2, -1, 1, 2};
            std::vector<glm::mat4> ghostSkins;
            std::vector<glm::vec3> ghostPositions(asset.skeleton.bones.size());

            for (int offset : offsets)
            {
                const float ghostTime = cursor + float(offset) * step;

                if (ghostTime < 0.0f || ghostTime > document.clip.duration)
                {
                    continue;
                }

                EvaluateClipPoseAtTime(document, asset, ghostTime, ghostSkins, !showSaved);

                if (ghostSkins.size() != asset.skeleton.bones.size())
                {
                    continue;
                }

                for (size_t b = 0; b < asset.skeleton.bones.size(); ++b)
                {
                    ghostPositions[b] = glm::vec3(ghostSkins[b] * glm::vec4(cachedBindPositions[b], 1.0f));
                }

                ImVec4 ghostCol = (offset < 0) ? pal.infoBlue : pal.warnAmber;
                ghostCol.w = (std::abs(offset) == 1) ? 0.30f : 0.18f;
                const ImU32 lineCol = ImGui::GetColorU32(ghostCol);
                const float thickness = (std::abs(offset) == 1) ? 1.8f : 1.2f;

                for (size_t b = 0; b < asset.skeleton.bones.size(); ++b)
                {
                    const int parent = asset.skeleton.bones[b].parentIndex;

                    if (parent < 0 || size_t(parent) >= ghostPositions.size())
                    {
                        continue;
                    }

                    ImVec2 a{};
                    ImVec2 c{};

                    if (projectLocal(ghostPositions[parent], a) && projectLocal(ghostPositions[b], c))
                    {
                        draw->AddLine(a, c, lineCol, thickness);
                        draw->AddCircleFilled(c, 2.0f, lineCol, 8);
                    }
                }
            }

            draw->PopClipRect();
        }

        // 3D Motion Trail for the currently selected IK effector or bone-bound control
        if (showControls && selectedControl >= 0 && selectedControl < int(document.rig.controls.size()))
        {
            const RigControl& trailControl = document.rig.controls[selectedControl];

            if ((!trailControl.effector.empty() || !trailControl.bindings.empty()) && document.clip.duration > 0.0f)
            {
                const std::vector<glm::vec3> trail = SampleTrajectory(document, asset, trailControl.name, 44, !showSaved);

                if (trail.size() >= 2)
                {
                    draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);

                    ImVec4 trailCol = pal.infoBlue;
                    trailCol.w = 0.78f;
                    const ImU32 trailU32 = ImGui::GetColorU32(trailCol);

                    for (size_t i = 0; i + 1 < trail.size(); ++i)
                    {
                        ImVec2 p0{};
                        ImVec2 p1{};

                        if (projectLocal(trail[i], p0) && projectLocal(trail[i + 1], p1))
                        {
                            draw->AddLine(p0, p1, trailU32, 1.8f);
                        }
                    }

                    // Keyframe tick dots along the 3D trail (union of .X/.Y/.Z for IK controls)
                    std::vector<float> keyTimes;

                    if (trailControl.effector.empty())
                    {
                        auto itTrack = document.clip.tracks.find(trailControl.name);

                        if (itTrack != document.clip.tracks.end())
                        {
                            for (const CurveKey& k : itTrack->second.keys)
                            {
                                keyTimes.push_back(k.time);
                            }
                        }
                    }
                    else
                    {
                        for (const char* suffix : {".X", ".Y", ".Z"})
                        {
                            auto itTrack = document.clip.tracks.find(trailControl.name + suffix);

                            if (itTrack != document.clip.tracks.end())
                            {
                                for (const CurveKey& k : itTrack->second.keys)
                                {
                                    keyTimes.push_back(k.time);
                                }
                            }
                        }
                    }

                    std::sort(keyTimes.begin(), keyTimes.end());

                    if (!keyTimes.empty())
                    {
                        const ImU32 keyU32 = ImGui::GetColorU32(pal.accent);
                        const ImU32 keyBorder = ImGui::GetColorU32(pal.textPrimary);
                        float lastTime = -1.0f;

                        for (float t : keyTimes)
                        {
                            if (lastTime >= 0.0f && std::abs(t - lastTime) < 1e-4f)
                            {
                                continue;
                            }

                            lastTime = t;
                            const float u = std::clamp(t / document.clip.duration, 0.0f, 1.0f);
                            const float fIdx = u * float(trail.size() - 1);
                            const size_t i0 = size_t(fIdx);
                            const size_t i1 = std::min(trail.size() - 1, i0 + 1);
                            const float frac = fIdx - float(i0);
                            const glm::vec3 pt = glm::mix(trail[i0], trail[i1], frac);
                            ImVec2 screenPt{};

                            if (projectLocal(pt, screenPt))
                            {
                                draw->AddCircleFilled(screenPt, 3.5f, keyU32, 12);
                                draw->AddCircle(screenPt, 3.5f, keyBorder, 12, 1.0f);
                            }
                        }
                    }

                    draw->PopClipRect();
                }
            }
        }

        if (showControls && !document.rig.controls.empty())
        {
            // Project 2D rig handles and find closest hovered handle
            struct ProjectedHandle
            {
                int index = -1;
                ImVec2 pos{};
                float radius = 6.0f;
                bool isIk = false;
            };

            std::vector<ProjectedHandle> handles;
            handles.reserve(document.rig.controls.size());

            int hoveredHandleIdx = -1;
            float bestHandleDistSq = FLT_MAX;

            for (int i = 0; i < int(document.rig.controls.size()); ++i)
            {
                const RigControl& c = document.rig.controls[i];

                if (c.effector.empty() && c.bindings.empty())
                {
                    continue;
                }

                const bool isIk = !c.effector.empty();
                const int bone = asset.skeleton.FindBoneIndex(isIk ? c.effector.c_str() : c.bindings.front().bone.c_str());
                ImVec2 pos{};

                if (!projectBone(bone, pos))
                {
                    continue;
                }

                handles.push_back({i, pos, c.handleRadius, isIk});

                if (viewportHovered && !ImGuizmo::IsUsing())
                {
                    const float dx = io.MousePos.x - pos.x;
                    const float dy = io.MousePos.y - pos.y;
                    const float distSq = dx * dx + dy * dy;
                    const float pickR = c.handleRadius + 4.0f;

                    if (distSq <= pickR * pickR && distSq < bestHandleDistSq)
                    {
                        bestHandleDistSq = distSq;
                        hoveredHandleIdx = i;
                    }
                }
            }

            // Draw projected 2D rig handles with selection ring and hover halo
            for (const ProjectedHandle& h : handles)
            {
                const RigControl& c = document.rig.controls[h.index];
                const ImU32 color = h.isIk
                                        ? ImGui::GetColorU32(pal.infoBlue)
                                        : ImGui::GetColorU32(ImVec4(c.handleColor[0], c.handleColor[1], c.handleColor[2], 1.0f));

                if (h.index == hoveredHandleIdx)
                {
                    ImVec4 haloCol = pal.accentHover;
                    haloCol.w = 0.28f;
                    draw->AddCircleFilled(h.pos, h.radius + 6.0f, ImGui::GetColorU32(haloCol), 24);
                    draw->AddCircle(h.pos, h.radius + 6.0f, ImGui::GetColorU32(pal.accentHover), 24, 1.5f);
                }

                if (h.index == selectedControl)
                {
                    draw->AddCircle(h.pos, h.radius + 3.5f, ImGui::GetColorU32(pal.accent), 24, 2.0f);
                }

                if (c.handleShape == 1)
                {
                    draw->AddRect({h.pos.x - h.radius, h.pos.y - h.radius}, {h.pos.x + h.radius, h.pos.y + h.radius},
                                  color, 1.5f, 0, 2.0f);
                }
                else if (c.handleShape == 2)
                {
                    draw->AddQuad({h.pos.x, h.pos.y - h.radius}, {h.pos.x + h.radius, h.pos.y},
                                  {h.pos.x, h.pos.y + h.radius}, {h.pos.x - h.radius, h.pos.y}, color, 2.0f);
                }
                else
                {
                    draw->AddCircle(h.pos, h.radius, color, 20, 2.0f);
                }
            }

            // Direct handle center priority over ImGuizmo::IsOver() when not actively using gizmo
            if (hoveredHandleIdx >= 0 && !viewportOrbiting && !viewportPanning)
            {
                const RigControl& hoveredCtrl = document.rig.controls[hoveredHandleIdx];
                ImGui::SetTooltip("%s", hoveredCtrl.name.c_str());

                if (!io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    selectedControl = hoveredHandleIdx;
                    SelectTrack(hoveredCtrl.name + (!hoveredCtrl.effector.empty() ? ".X" : ""));
                    handleClicked = true;
                }
            }

            // Active gizmo manipulation (IK Translate or single-axis FK Rotate/Move)
            if (selectedControl >= 0 && selectedControl < int(document.rig.controls.size()))
            {
                const RigControl& control = document.rig.controls[selectedControl];

                if (!control.effector.empty())
                {
                    // IK Control: Translate target (pal.infoBlue) or pole guide (pal.warnAmber)
                    const int effectorIdx = asset.skeleton.FindBoneIndex(control.effector.c_str());
                    const int poleIdx = (effectorIdx >= 0) ? asset.skeleton.bones[effectorIdx].parentIndex : -1;
                    const int activeTip = showPole ? poleIdx : effectorIdx;

                    modeLabel = showPole ? TR("IK Pole", "Polo IK") : TR("IK Target", "Objetivo IK");
                    modeColor = showPole ? pal.warnAmber : pal.infoBlue;

                    // Draw pole connector guide when pole mode is active
                    ImVec2 effScreen{};
                    ImVec2 poleScreen{};

                    if (showPole && projectBone(effectorIdx, effScreen) && projectBone(poleIdx, poleScreen))
                    {
                        draw->AddLine(effScreen, poleScreen, ImGui::GetColorU32(pal.warnAmber), 1.5f);
                        draw->AddCircle(poleScreen, 8.0f, ImGui::GetColorU32(pal.warnAmber), 20, 2.0f);
                    }
                    else if (!showPole && projectBone(effectorIdx, effScreen))
                    {
                        draw->AddCircle(effScreen, 9.0f, ImGui::GetColorU32(pal.infoBlue), 24, 1.5f);
                    }

                    if (activeTip >= 0 && size_t(activeTip) < globals.size())
                    {
                        glm::mat4 handle = glm::translate(glm::mat4(1.0f), glm::vec3(world * globals[activeTip][3]));
                        ImGuizmo::PushID("AnimationIK");
                        ImGuizmo::SetDrawlist();
                        ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);

                        if (!handleClicked && !viewportOrbiting && !viewportPanning &&
                            ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), ImGuizmo::TRANSLATE,
                                                 ImGuizmo::WORLD, glm::value_ptr(handle)))
                        {
                            Stop(editor);
                            const glm::vec3 target(glm::inverse(world) * handle[3]);

                            for (int axis = 0; axis < 3; ++axis)
                            {
                                document.clip.tracks[control.name + (showPole ? ".Pole." : ".") + "XYZ"[axis]].Set(
                                    cursor, target[axis]);
                            }

                            Mark();
                        }

                        ImGuizmo::PopID();
                    }
                }
                else if (!control.bindings.empty())
                {
                    // FK bone-bound control: single-axis ROTATE_X/Y/Z or TRANSLATE_X/Y/Z (no dead Rotate on Pos bindings)
                    const RigBinding& primary = control.bindings.front();
                    const int boneIdx = asset.skeleton.FindBoneIndex(primary.bone.c_str());
                    const bool isPosBinding = primary.axis >= 3 && primary.axis <= 5;
                    const bool useRotate = !isPosBinding;

                    modeLabel = useRotate ? TR("FK Rotate", "Rotación FK") : TR("FK Move", "Mover FK");
                    modeColor = pal.textPrimary;

                    if (boneIdx >= 0 && size_t(boneIdx) < globals.size())
                    {
                        glm::mat4 boneWorld = world * globals[boneIdx];

                        // Orthonormalize basis so ImGuizmo renders cleanly regardless of mesh scale
                        glm::vec3 col0 = glm::normalize(glm::vec3(boneWorld[0]));
                        glm::vec3 col1 = glm::normalize(glm::vec3(boneWorld[1]));
                        glm::vec3 col2 = glm::normalize(glm::cross(col0, col1));
                        col1 = glm::cross(col2, col0);
                        glm::mat4 handle(1.0f);
                        handle[0] = glm::vec4(col0, 0.0f);
                        handle[1] = glm::vec4(col1, 0.0f);
                        handle[2] = glm::vec4(col2, 0.0f);
                        handle[3] = boneWorld[3];

                        const glm::mat4 beforeHandle = handle;
                        ImGuizmo::OPERATION op = ImGuizmo::ROTATE_X;

                        switch (primary.axis)
                        {
                        case 0:
                            op = ImGuizmo::ROTATE_X;
                            break;
                        case 1:
                            op = ImGuizmo::ROTATE_Y;
                            break;
                        case 2:
                            op = ImGuizmo::ROTATE_Z;
                            break;
                        case 3:
                            op = ImGuizmo::TRANSLATE_X;
                            break;
                        case 4:
                            op = ImGuizmo::TRANSLATE_Y;
                            break;
                        case 5:
                            op = ImGuizmo::TRANSLATE_Z;
                            break;
                        default:
                            op = useRotate ? ImGuizmo::ROTATE : ImGuizmo::TRANSLATE;
                            break;
                        }

                        const ImGuizmo::MODE space = gizmoLocal ? ImGuizmo::LOCAL : ImGuizmo::WORLD;

                        ImGuizmo::PushID("AnimationFK");
                        ImGuizmo::SetDrawlist();
                        ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);

                        if (!handleClicked && !viewportOrbiting && !viewportPanning &&
                            ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), op, space,
                                                 glm::value_ptr(handle)))
                        {
                            Stop(editor);
                            const float gain = (std::abs(primary.gain) > 1e-4f) ? primary.gain : 1.0f;
                            float currentVal = document.clip.tracks.count(control.name)
                                                   ? document.clip.tracks.at(control.name).Sample(cursor)
                                                   : 0.0f;

                            const glm::mat4 localDelta = glm::inverse(beforeHandle) * handle;
                            float deltaVal = 0.0f;

                            if (useRotate && primary.axis >= 0 && primary.axis <= 2)
                            {
                                const glm::quat dq = glm::quat_cast(glm::mat3(localDelta));
                                const glm::vec3 eulerDeg = glm::degrees(glm::eulerAngles(dq));
                                deltaVal = eulerDeg[primary.axis] / gain;
                            }
                            else if (isPosBinding)
                            {
                                const glm::vec3 transDelta = glm::vec3(localDelta[3]);
                                deltaVal = transDelta[primary.axis - 3] / gain;
                            }

                            const float nextVal = std::clamp(currentVal + deltaVal, control.minimum, control.maximum);
                            SelectTrack(control.name);
                            document.clip.tracks[control.name].Set(cursor, nextVal);
                            Mark();
                        }

                        ImGuizmo::PopID();
                    }
                }
            }
        }
    }

    // Camera navigation (RMB, Alt+LMB, or LMB on empty space = 360 orbit; MMB / Shift+RMB = pan; Wheel = zoom)
    // Captured on mouse press until mouse release so orbiting never stops if the cursor leaves the viewport rect.
    if (viewportHovered)
    {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            if (io.KeyShift)
            {
                viewportPanning = true;
                viewportOrbiting = false;
            }
            else
            {
                viewportOrbiting = true;
                viewportPanning = false;
            }
        }
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
        {
            viewportPanning = true;
            viewportOrbiting = false;
        }
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            const bool gizmoBusy = !editingGraph && showControls && (ImGuizmo::IsOver() || ImGuizmo::IsUsing());

            if (io.KeyAlt || (!handleClicked && !gizmoBusy))
            {
                viewportOrbiting = true;
                viewportPanning = false;
            }
        }

        if (io.MouseWheel != 0.0f)
        {
            const float distance = glm::length(camera.position - focusPoint);
            const float nextDist = std::clamp(distance * std::pow(0.85f, io.MouseWheel), 0.1f, 200.0f);
            const glm::vec3 dir = (distance > 1e-4f) ? ((camera.position - focusPoint) / distance) : -camera.Forward();
            camera.position = focusPoint + dir * nextDist;
        }
    }

    if (viewportOrbiting)
    {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            viewportOrbiting = false;
        }
        else
        {
            const float distance = std::max(0.05f, glm::length(camera.position - focusPoint));
            camera.yaw += io.MouseDelta.x * 0.30f;
            camera.pitch = std::clamp(camera.pitch - io.MouseDelta.y * 0.30f, -89.0f, 89.0f);
            camera.position = focusPoint - camera.Forward() * distance;
        }
    }

    if (viewportPanning)
    {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
        {
            viewportPanning = false;
        }
        else
        {
            const glm::vec3 forward = camera.Forward();
            const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 up = glm::cross(right, forward);
            const float distance = std::max(0.05f, glm::length(camera.position - focusPoint));
            const glm::vec3 pan = (up * io.MouseDelta.y - right * io.MouseDelta.x) * distance / std::max(1.0f, size.y);
            focusPoint += pan;
            camera.position += pan;
        }
    }

    // Bottom-left compact translucent mode overlay badge (pal.bgCard @ 85% alpha + pal.borderSubtle)
    const char* spaceTag = gizmoLocal ? TR("Local", "Local") : TR("World", "Mundo");
    const char* orbitHint = TR("Drag / RMB: Orbit", "Arrastrar / RMB: Orbitar");
    char badgeText[200]{};

    if (!editingGraph && selectedControl >= 0 && selectedControl < int(document.rig.controls.size()) &&
        document.rig.controls[selectedControl].effector.empty() &&
        !document.rig.controls[selectedControl].bindings.empty())
    {
        std::snprintf(badgeText, sizeof(badgeText), "%s (%s)  |  %s  ·  %s",
                      modeLabel, spaceTag, actor->name.c_str(), orbitHint);
    }
    else
    {
        std::snprintf(badgeText, sizeof(badgeText), "%s  |  %s  ·  %s",
                      modeLabel, actor->name.c_str(), orbitHint);
    }

    const ImVec2 textSize = ImGui::CalcTextSize(badgeText);
    const float padX = 10.0f;
    const float padY = 5.0f;
    const float margin = 10.0f;
    const ImVec2 badgeMin{origin.x + margin, origin.y + size.y - textSize.y - padY * 2.0f - margin};
    const ImVec2 badgeMax{badgeMin.x + textSize.x + padX * 2.0f, badgeMin.y + textSize.y + padY * 2.0f};

    ImVec4 badgeBg = pal.bgCard;
    badgeBg.w = 0.85f;
    draw->AddRectFilled(badgeMin, badgeMax, ImGui::GetColorU32(badgeBg), pal.rounding);
    draw->AddRect(badgeMin, badgeMax, ImGui::GetColorU32(pal.borderSubtle), pal.rounding, 0, 1.0f);
    draw->AddText({badgeMin.x + padX, badgeMin.y + padY}, ImGui::GetColorU32(modeColor), badgeText);
}
