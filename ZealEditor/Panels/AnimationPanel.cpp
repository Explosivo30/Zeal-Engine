#include "AnimationPanel.h"

using namespace AnimationWidgets;

std::unique_ptr<EditorPanel> CreateAnimationPanel()
{
    return std::make_unique<AnimationPanel>();
}

void Editor::OpenAnimation(uint32_t id, const std::string& key)
{
    if (AnimationPanel* panel = static_cast<AnimationPanel*>(FindPanel("Animation")))
    {
        panel->Request(id, key);
    }
}

void AnimationPanel::Load(Editor& editor, uint32_t id, const std::string& key)
{
    AssetManager& assets = editor.assets;
    AnimationDocument next;
    const std::string path = key.empty() ? "" : assets.ResolveKey(key);

    if (!path.empty())
    {
        next = AnimationDocument::Load(assets.Path(path));
    }

    if (!next.clip.voice.empty())
    {
        assets.Path(next.clip.voice);
    }

    GameObject* actor = editor.scene.Find(id);

    if (!next.model.empty() && (!actor || !actor->skinnedMesh ||
                                assets.ResolveKey(actor->skinnedMesh->modelAsset) != assets.ResolveKey(next.model)))
    {
        actor = nullptr;

        for (GameObject& candidate : editor.scene.objects)
        {
            if (candidate.skinnedMesh &&
                assets.ResolveKey(candidate.skinnedMesh->modelAsset) == assets.ResolveKey(next.model))
            {
                actor = &candidate;
                break;
            }
        }
    }

    std::string model;

    if (actor && actor->skinnedMesh)
    {
        model = actor->skinnedMesh->modelAsset;
    }
    else if (!next.model.empty())
    {
        model = next.model;
    }
    else if (path.empty() && !document.model.empty())
    {
        model = document.model;
    }
    else
    {
        throw std::runtime_error(TR("Select the matching character in the scene first.",
                                    "Selecciona primero el personaje compatible en la escena."));
    }

    const SkinnedModelAsset* asset = assets.GetSkinnedAsset(model);

    if (!asset)
    {
        throw std::runtime_error(
            TR("Cannot load this model. See Console.", "No se puede cargar el modelo. Consulta la consola."));
    }

    if (path.empty())
    {
        next.rig = DetectAnimationRig(*asset);

        if (actor && actor->animator)
        {
            const int source = asset->FindClipIndex(actor->animator->clipName.c_str());

            if (source >= 0)
            {
                next.clip.source = asset->clips[source].name;
                next.clip.duration = std::max(0.1f, asset->clips[source].duration);
                next.clip.events = asset->clips[source].events;
            }
        }
    }

    next.model = assets.GuidFor(assets.ResolveKey(model));

    if (next.model.empty())
    {
        next.model = model;
    }

    Stop(editor);
    actorId = (actor && actor->skinnedMesh) ? actor->id : 0;
    if (actorId == 0)
    {
        sceneView = false;
    }
    document = std::move(next);
    Snapshot(editor);
    resource = path;

    boneNames.clear();

    for (const Bone& bone : asset->skeleton.bones)
    {
        boneNames.push_back(bone.name);
    }

    cursor = 0.0f;
    selectedControl = 0;
    selectedLayer = 0;
    selectedState = 0;
    selectedKey = -1;

    const auto& tracks = document.clip.tracks;
    const auto busiest = std::max_element(
        tracks.begin(), tracks.end(),
        [](const auto& a, const auto& b)
        {
            return a.second.keys.size() < b.second.keys.size();
        });

    track.clear();

    if (busiest != tracks.end())
    {
        SelectTrack(busiest->first);
    }

    notice.clear();
    rigProfile.clear();
    faceProfile.clear();
    filter.clear();
    faceFilter.clear();
    undo.clear();
    redo.clear();
    savedUndoDepth = 0;
    dirty = false;
    gesture = false;
    gestureStart = document;
    preservedPlaybackValues.clear();
    restorePlaybackValues = false;
    viewportOrbiting = false;
    viewportPanning = false;
    cachedBindPositions.clear();
    cachedBindAsset = nullptr;
    graphReady = false;
    editingGraph = !document.layers.empty();
    showSaved = !document.clip.baked.empty();

    ResetGraphUi(this);
    ResetTimelineUi(this);
    FrameCharacter(*asset);
}

void AnimationPanel::PushUndoSnapshot()
{
    if (static_cast<int>(undo.size()) < savedUndoDepth)
    {
        savedUndoDepth = -1;
    }

    if (undo.size() >= ZealConstants::Animation::MaxUndoSteps)
    {
        undo.erase(undo.begin());
        savedUndoDepth = (savedUndoDepth > 0) ? (savedUndoDepth - 1) : -1;
    }

    undo.push_back(document);
    redo.clear();
    gesture = false;
    gestureStart = document;
}

void AnimationPanel::PerformUndo(Editor& editor)
{
    if (undo.empty())
    {
        return;
    }

    Stop(editor);

    if (editingGraph)
    {
        preservedPlaybackValues = playback.values;
        restorePlaybackValues = true;
    }

    redo.push_back(document);
    document = std::move(undo.back());
    undo.pop_back();
    gesture = false;
    gestureStart = document;
    graphReady = false;
    dirty = (static_cast<int>(undo.size()) != savedUndoDepth);
    showSaved = false;
}

void AnimationPanel::PerformRedo(Editor& editor)
{
    if (redo.empty())
    {
        return;
    }

    Stop(editor);

    if (editingGraph)
    {
        preservedPlaybackValues = playback.values;
        restorePlaybackValues = true;
    }

    undo.push_back(document);
    document = std::move(redo.back());
    redo.pop_back();
    gesture = false;
    gestureStart = document;
    graphReady = false;
    dirty = (static_cast<int>(undo.size()) != savedUndoDepth);
    showSaved = false;
}

void AnimationPanel::FrameCharacter(const SkinnedModelAsset& asset)
{
    const glm::mat4 world = (actorId != 0) ? environment.WorldMatrix(actorId) : isolated.WorldMatrix(previewActorId);
    focusPoint = glm::vec3(world * glm::vec4((asset.boundsMax + asset.boundsMin) * 0.5f, 1.0f));
    const float radius =
        std::max(0.5f, glm::length(glm::vec3(world * glm::vec4(asset.boundsMax - asset.boundsMin, 0.0f))));
    camera.position = focusPoint + glm::vec3(0.0f, 0.0f, radius * 1.35f);
    camera.LookAt(focusPoint);
}

void AnimationPanel::Assign(Editor& editor, const std::string& key)
{
    GameObject* actor = editor.scene.Find(actorId);

    if (!actor || editor.IsPlaying() || editor.IsObjectLockedByOther(actorId))
    {
        throw std::runtime_error(
            TR("Stop Play and unlock the actor to assign.", "Detén Play y desbloquea el personaje para asignar."));
    }

    editor.Remember("Assign animation");

    if (!actor->animator)
    {
        actor->animator.emplace();
    }

    AnimatorComponent& animator = *actor->animator;
    animator.animationAsset = editor.assets.GuidFor(key);

    if (animator.animationAsset.empty())
    {
        animator.animationAsset = key;
    }

    animator.clipOverrides.clear();
    animator.currentTime = 0.0f;
    animator.playing = true;
    editor.SendObjectToCollab(actorId);

    notice =
        TR("Assigned. Save the scene to keep the change.", "Asignado. Guarda la escena para conservar el cambio.");
}

void AnimationPanel::Save(Editor& editor, const SkinnedModelAsset& asset, const std::string& path, bool create)
{
    AssetManager& assets = editor.assets;
    const std::filesystem::path destination = assets.Path(path);

    if (create && std::filesystem::exists(destination))
    {
        throw std::runtime_error(TR("Name already used. Choose another.", "Ese nombre ya existe. Elige otro."));
    }

    const std::string extension = destination.extension().string();
    const bool library = extension == ".zealrig" || extension == ".zealface";
    AnimationDocument output = document;

    if (library)
    {
        output.layers.clear();
        output.parameters.clear();
        output.clip = {};
    }
    else if (!editingGraph)
    {
        BakeAnimation(output, asset);
    }
    else
    {
        AnimationPlayback validation;
        validation.Initialize(output, asset, &assets);
    }

    output.Validate(asset);
    std::filesystem::create_directories(destination.parent_path());
    output.Save(destination);
    assets.Scan();

    if (!editor.IsPlaying() && !library)
    {
        editor.animators.clear();
    }

    if (!library)
    {
        document = std::move(output);
        resource = path;
        savedUndoDepth = static_cast<int>(undo.size());
        dirty = false;
        showSaved = true;
        graphReady = false;
    }

    notice = TR("Saved: ", "Guardado: ") + path;
}

void AnimationPanel::DrawToolbar(Editor& editor, const SkinnedModelAsset& asset)
{
    const auto pal = ZealUI::BuildPalette();
    const ImGuiIO& io = ImGui::GetIO();
    const bool shortcut = editor.animationFocused && io.KeyCtrl && !io.WantTextInput && !ImGui::IsAnyItemActive();
    const bool bound = actorId != 0;
    const std::string extension = editingGraph ? ".zealgraph" : ".zealanim";
    const bool saved = std::filesystem::path(resource).extension() == extension;

    // Keyboard shortcuts (Ctrl+S, Ctrl+Shift+S, Ctrl+Z, Ctrl+Y)
    if (shortcut && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false))
    {
        if (saved)
        {
            Save(editor, asset, resource, false);
        }
        else
        {
            saveExtension = extension;
        }
    }

    if (shortcut && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false))
    {
        saveExtension = extension;
    }

    if (shortcut && !undo.empty() && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false))
    {
        PerformUndo(editor);
    }

    if (shortcut && !redo.empty() &&
        (ImGui::IsKeyPressed(ImGuiKey_Y, false) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false))))
    {
        PerformRedo(editor);
    }

    // Single-row themed toolbar surface
    const float barHeight = 36.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.bgToolbar);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.borderSubtle);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 4.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.0f, 4.0f});
    ImGui::BeginChild("##AnimToolbar", {0.0f, barHeight}, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const float btnH = 26.0f;

    // [Clip | Graph] segmented mode switch
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {2.0f, 4.0f});

    if (RebelUI::Button(TR("Clip", "Clip"), {54.0f, btnH}, RebelUI::Kind::Toggle, !editingGraph))
    {
        if (editingGraph)
        {
            Request(actorId, "@new");
        }
    }

    ImGui::SameLine();

    if (RebelUI::Button(TR("Graph", "Grafo"), {62.0f, btnH}, RebelUI::Kind::Toggle, editingGraph))
    {
        if (!editingGraph)
        {
            Request(actorId, "@graph");
        }
    }

    ImGui::PopStyleVar();

    ImGui::SameLine();

    // File menu popup (New Clip, New Graph, Open, Save, Save Copy, Assign)
    if (RebelUI::Button(TR("File##AnimFile", "Archivo##AnimFile"), {72.0f, btnH}, RebelUI::Kind::Secondary, false,
                        RebelUI::Icon::Folder))
    {
        ImGui::OpenPopup("##AnimFilePopup");
    }

    if (ImGui::BeginPopup("##AnimFilePopup"))
    {
        if (ImGui::MenuItem(TR("New Clip", "Nuevo clip")))
        {
            Request(actorId, "@new");
        }

        if (ImGui::MenuItem(TR("New Graph", "Nuevo grafo")))
        {
            Request(actorId, "@graph");
        }

        if (ImGui::BeginMenu(TR("Open", "Abrir")))
        {
            bool anyAsset = false;

            for (const AssetEntry& entry : editor.assets.Entries())
            {
                if (entry.kind == AssetKind::Clip || entry.kind == AssetKind::AnimatorGraph)
                {
                    anyAsset = true;

                    if (ImGui::MenuItem(entry.key.c_str(), nullptr, resource == entry.key))
                    {
                        Request(actorId, entry.key);
                    }
                }
            }

            if (!anyAsset)
            {
                ImGui::MenuItem(TR("No animation assets", "Sin assets de animación"), nullptr, false, false);
            }

            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (ImGui::MenuItem(TR("Save", "Guardar"), "Ctrl+S"))
        {
            if (saved)
            {
                Save(editor, asset, resource, false);
            }
            else
            {
                saveExtension = extension;
            }
        }

        if (ImGui::MenuItem(TR("Save Copy...", "Guardar copia..."), "Ctrl+Shift+S"))
        {
            saveExtension = extension;
        }

        ImGui::Separator();

        const bool canAssign = saved && !dirty && bound && !editor.IsPlaying();

        if (ImGui::MenuItem(TR("Assign to Actor", "Asignar al personaje"), nullptr, false, canAssign))
        {
            Assign(editor, resource);
        }
        if (!bound && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::SetTooltip("%s", TR("Standalone preview: no matching character in the active scene.",
                                       "Vista independiente: no hay ningún personaje compatible en la escena activa."));
        }

        if (!editingGraph && !dirty && !document.clip.baked.empty())
        {
            ImGui::Separator();
            ImGui::MenuItem(TR("Preview Baked Pose", "Previsualizar pose horneada"), nullptr, &showSaved);
        }

        ImGui::EndPopup();
    }

    ImGui::SameLine();

    // Quick Save icon button
    if (RebelUI::IconButton("##QuickSave", RebelUI::Icon::Save, TR("Save (Ctrl+S)", "Guardar (Ctrl+S)"),
                            {btnH, btnH}, dirty ? RebelUI::Kind::Primary : RebelUI::Kind::Icon))
    {
        if (saved)
        {
            Save(editor, asset, resource, false);
        }
        else
        {
            saveExtension = extension;
        }
    }

    ImGui::SameLine();

    // Undo / Redo icon buttons
    ImGui::BeginDisabled(undo.empty());

    if (RebelUI::IconButton("##AnimUndo", RebelUI::Icon::Undo, TR("Undo (Ctrl+Z)", "Deshacer (Ctrl+Z)"), {btnH, btnH}))
    {
        PerformUndo(editor);
    }

    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(redo.empty());

    if (RebelUI::IconButton("##AnimRedo", RebelUI::Icon::Redo, TR("Redo (Ctrl+Y)", "Rehacer (Ctrl+Y)"), {btnH, btnH}))
    {
        PerformRedo(editor);
    }

    ImGui::EndDisabled();

    // Right-aligned viewport utility controls: Scene Ref, Handles, Onion, Frame, Preview (Graph), Detach
    const bool hasViewports = (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0;
    const float refreshW = sceneView ? (btnH + 6.0f) : 0.0f;
    const float clipExtrasW = editingGraph ? (76.0f + 6.0f) : (70.0f + 6.0f + 60.0f + 6.0f);
    const float detachW = hasViewports ? (68.0f + 6.0f) : 0.0f;
    const float rightClusterW = 84.0f + 6.0f + refreshW + clipExtrasW + btnH + 6.0f + detachW;
    const float targetX = ImGui::GetWindowWidth() - rightClusterW - 8.0f;

    // Compact resource / notice readout in the middle (ellipsis-clamped so right cluster never clips)
    const std::string displayName = resource.empty()
                                        ? std::string(TR("Untitled", "Sin título"))
                                        : std::filesystem::path(resource).filename().string();

    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(dirty ? pal.warnAmber : pal.textSecondary, "%s%s", displayName.c_str(), dirty ? "*" : "");

    if (!notice.empty())
    {
        ImGui::SameLine();
        const float maxNoticeW = targetX - ImGui::GetCursorPosX() - 12.0f;

        if (maxNoticeW > 32.0f)
        {
            std::string shown = "|  " + notice;

            if (ImGui::CalcTextSize(shown.c_str()).x > maxNoticeW)
            {
                const std::string prefix = "|  ";
                const std::string ellipsis = "...";
                std::string body = notice;

                while (!body.empty() && ImGui::CalcTextSize((prefix + body + ellipsis).c_str()).x > maxNoticeW)
                {
                    body.pop_back();
                }

                shown = body.empty() ? "" : (prefix + body + ellipsis);
            }

            if (!shown.empty())
            {
                ImGui::TextColored(pal.textMuted, "%s", shown.c_str());

                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", notice.c_str());
                }
            }
        }
    }

    if (targetX > ImGui::GetCursorPosX() + 8.0f)
    {
        ImGui::SameLine(targetX);
    }
    else
    {
        ImGui::SameLine();
    }

    ImGui::BeginDisabled(!bound);
    if (RebelUI::Button(TR("Scene Ref", "Escena"), {84.0f, btnH}, RebelUI::Kind::Toggle, sceneView && bound,
                        RebelUI::Icon::Scene))
    {
        SetSceneReference(!sceneView);
    }
    ImGui::EndDisabled();
    if (!bound && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("%s", TR("Unavailable in standalone preview (no matching character in the active scene).",
                                   "No disponible en vista independiente (no hay personaje compatible en la escena)."));
    }

    if (sceneView && bound)
    {
        ImGui::SameLine();

        if (RebelUI::IconButton("##RefreshScene", RebelUI::Icon::Refresh,
                                TR("Refresh scene snapshot", "Actualizar captura de escena"), {btnH, btnH}))
        {
            Snapshot(editor);
        }
    }

    if (!editingGraph)
    {
        ImGui::SameLine();

        if (RebelUI::Button(TR("Handles", "Controles"), {70.0f, btnH}, RebelUI::Kind::Toggle, showControls))
        {
            showControls = !showControls;
        }

        ImGui::SameLine();

        if (RebelUI::Button(TR("Onion", "Cebolla"), {60.0f, btnH}, RebelUI::Kind::Toggle, showOnionSkin))
        {
            showOnionSkin = !showOnionSkin;
        }

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        {
            ImGui::SetTooltip("%s", TR("Toggle onion skinning", "Activar papel cebolla"));
        }
    }
    else
    {
        ImGui::SameLine();

        if (RebelUI::Button(TR("Preview", "Vista 3D"), {76.0f, btnH}, RebelUI::Kind::Toggle, showGraphPreview,
                            RebelUI::Icon::Eye))
        {
            showGraphPreview = !showGraphPreview;
        }
    }

    ImGui::SameLine();

    if (RebelUI::IconButton("##FrameActor", RebelUI::Icon::Camera, TR("Frame character (F)", "Encuadrar personaje (F)"),
                            {btnH, btnH}))
    {
        FrameCharacter(asset);
    }

    if (hasViewports)
    {
        ImGui::SameLine();
        const bool detached = viewportId != ImGui::GetMainViewport()->ID;

        if (RebelUI::Button(detached ? TR("Dock", "Acoplar") : TR("Detach", "Separar"), {68.0f, btnH},
                            RebelUI::Kind::Utility, detached))
        {
            SetSeparateWindow(!detached);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

// Keep prompts inside the studio, including when it has its own OS window.
// Leave the current document intact until a replacement has loaded successfully.
bool AnimationPanel::DrawDocumentPrompt(Editor& editor)
{
    if (!request && saveExtension.empty())
    {
        return false;
    }

    const auto pal = ZealUI::BuildPalette();
    Stop(editor);

    const bool creating = request && pendingKey == "@new";
    const bool saving = !saveExtension.empty();
    const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false);

    if (cancel)
    {
        request = false;
        saveExtension.clear();
        promptError.clear();
        return false;
    }

    if (request && dirty && !saving)
    {
        ImGui::Spacing();
        ImGui::TextColored(pal.warnAmber, "%s",
                           TR("This animation has unsaved changes.", "Esta animación tiene cambios sin guardar."));
        ImGui::Spacing();

        if (AnimationButton("Save a copy first", "Guardar una copia antes", true, RebelUI::Kind::Primary, false,
                            RebelUI::Icon::Save))
        {
            newName.clear();
            saveExtension = editingGraph ? ".zealgraph" : ".zealanim";
            promptError.clear();
            return true;
        }

        ImGui::SameLine();

        if (AnimationButton("Keep editing", "Seguir editando"))
        {
            request = false;
            return true;
        }

        if (!creating && !AnimationButton("Discard changes and continue", "Descartar cambios y continuar", true,
                                          RebelUI::Kind::Destructive, false, RebelUI::Icon::Trash))
        {
            return true;
        }
    }

    try
    {
        if (creating || saving)
        {
            const bool newClip = creating && !saving;
            std::string& name = newClip ? clipName : newName;
            const std::string extension = newClip ? ".zealanim" : saveExtension;
            const std::string folder = "Assets/Animations/";

            if (name.empty() && !ImGui::IsAnyItemActive())
            {
                const std::string baseName = newClip ? "Clip" : "Copy";
                name = baseName;

                for (int i = 2; std::filesystem::exists(editor.assets.Path(folder + name + extension)); ++i)
                {
                    name = baseName + " " + std::to_string(i);
                }

                ImGui::SetKeyboardFocusHere();
            }

            ImGui::SeparatorText(newClip ? TR("New clip", "Nuevo clip") : TR("Save a copy", "Guardar copia"));
            ImGui::SetNextItemWidth(320.0f);

            if (EditName(TR("Name", "Nombre"), name))
            {
                promptError.clear();
            }

            const bool valid = !name.empty() && name.front() != '.' && name.back() != '.' &&
                               name.front() != ' ' && name.back() != ' ' &&
                               name.find_first_of("/\\:*?\"<>|") == std::string::npos;
            const std::string path = folder + name + extension;
            ImGui::TextColored(pal.textMuted, "%s", path.c_str());

            const bool discard = newClip && dirty;
            const bool accepted = AnimationButton(
                discard ? "Discard changes and create clip" : "Create",
                discard ? "Descartar cambios y crear clip" : "Crear", valid,
                discard ? RebelUI::Kind::Destructive : RebelUI::Kind::Primary);

            ImGui::SameLine();

            if (AnimationButton("Cancel", "Cancelar"))
            {
                request = false;
                saveExtension.clear();
                promptError.clear();
                return true;
            }

            if (!valid)
            {
                ImGui::TextColored(pal.warnAmber, "%s",
                                   TR("Choose a valid file name.", "Elige un nombre de archivo válido."));
            }

            if (!accepted)
            {
                if (!promptError.empty())
                {
                    ImGui::TextColored(pal.dangerText, "%s", promptError.c_str());
                }

                return true;
            }

            const SkinnedModelAsset* asset = editor.assets.GetSkinnedAsset(document.model);

            if (!asset)
            {
                throw std::runtime_error(TR("Missing model", "Falta el modelo"));
            }

            if (saving)
            {
                Save(editor, *asset, path, true);

                if (creating && clipName == name)
                {
                    clipName.clear();
                }

                newName.clear();
                saveExtension.clear();
                promptError.clear();
                return true;
            }

            const auto destination = editor.assets.Path(path);

            if (std::filesystem::exists(destination))
            {
                throw std::runtime_error(TR("Name already used. Choose another.", "Ese nombre ya existe. Elige otro."));
            }

            AnimationDocument blank;
            blank.model = document.model;
            blank.rig = DetectAnimationRig(*asset);
            blank.Validate(*asset);
            std::filesystem::create_directories(destination.parent_path());
            blank.Save(destination);
            editor.assets.Scan();
            pendingKey = path;
        }

        if (pendingKey == "@close")
        {
            dirty = false;
            request = false;
            open = false;
            preview.reset();
            actorId = 0;
            previewActorId = 0;
            return true;
        }

        const bool graph = pendingKey == "@graph";
        Load(editor, pendingId, graph ? "" : pendingKey);
        request = false;

        if (creating)
        {
            notice = TR("Created: ", "Creado: ") + resource;
        }

        if (graph)
        {
            editingGraph = true;
            document.clip = {};
            document.rig = {};
            GraphLayer base;
            base.states.push_back({"Idle", ""});
            document.layers.push_back(base);
        }
    }
    catch (const std::exception& e)
    {
        if (saving || creating)
        {
            promptError = e.what();
            ImGui::TextColored(pal.dangerText, "%s", promptError.c_str());
            return true;
        }

        request = false;
        notice = e.what();
    }

    return false;
}

void AnimationPanel::Draw(Editor& editor, float dt)
{
    const auto pal = ZealUI::BuildPalette();
    ImGui::SetNextWindowSizeConstraints({690.0f, 510.0f}, {FLT_MAX, FLT_MAX});
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    const ImVec2 room = mainViewport->WorkSize;
    const ImGuiCond condition = moveWindow ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize({std::min(1150.0f, room.x - 32.0f), std::min(770.0f, room.y - 32.0f)}, condition);
    ImGui::SetNextWindowPos(mainViewport->GetWorkCenter(), condition, {0.5f, 0.5f});

    ImGuiWindowClass windowClass;
    windowClass.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoDecoration | ImGuiViewportFlags_NoTaskBarIcon;

    if (separateWindow)
    {
        windowClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
    }

    ImGui::SetNextWindowClass(&windowClass);

    if (moveWindow)
    {
        ImGui::SetNextWindowDockID(0);

        if (!separateWindow)
        {
            ImGui::SetNextWindowViewport(mainViewport->ID);
        }

        moveWindow = false;
    }

    if (focus)
    {
        ImGui::SetNextWindowFocus();
        focus = false;
    }

    const std::string title = ZealUI::PanelTitle("Animation Studio", "Estudio de animación", "Animation");

    // The preview and curves own their drag gestures. Only the title bar moves the studio.
    ImGuiIO& io = ImGui::GetIO();
    const bool titleBarOnly = io.ConfigWindowsMoveFromTitleBarOnly;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    const bool visible = ImGui::Begin(title.c_str(), &open, dirty ? ImGuiWindowFlags_UnsavedDocument : 0);
    io.ConfigWindowsMoveFromTitleBarOnly = titleBarOnly;

    viewportId = ImGui::GetWindowViewport()->ID;
    editor.animationFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    if (ImGui::IsWindowDocked())
    {
        separateWindow = false;
    }

    if (!open)
    {
        saveExtension.clear();
        promptError.clear();
        Stop(editor);

        if (dirty)
        {
            open = true;
            request = true;
            pendingId = 0;
            pendingKey = "@close";
        }
        else
        {
            preview.reset();
        }
    }

    if (!visible || !open)
    {
        ImGui::End();
        return;
    }

    if (DrawDocumentPrompt(editor))
    {
        ImGui::End();
        return;
    }

    std::string activeModelKey;

    if (actorId != 0)
    {
        const GameObject* obj = editor.scene.Find(actorId);
        if (obj && obj->skinnedMesh &&
            editor.assets.ResolveKey(obj->skinnedMesh->modelAsset) == editor.assets.ResolveKey(document.model))
        {
            activeModelKey = obj->skinnedMesh->modelAsset;
        }
    }
    else if (!document.model.empty())
    {
        activeModelKey = document.model;
        if (previewActorId == 0 || !isolated.Find(previewActorId))
        {
            Snapshot(editor);
        }
    }

    if (activeModelKey.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", TR("Select a character with a GLB or glTF model in the hierarchy.",
                                    "Selecciona en la jerarquía un personaje con modelo GLB o glTF."));
        ImGui::Spacing();

        if (AnimationButton("Open selected character", "Abrir personaje seleccionado", true, RebelUI::Kind::Primary,
                            false, RebelUI::Icon::Characters))
        {
            Request(editor.SelectedId(), "");
        }

        if (!notice.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(pal.textMuted, "%s", notice.c_str());
        }

        ImGui::End();
        return;
    }

    const SkinnedModelAsset* asset = editor.assets.GetSkinnedAsset(activeModelKey);

    if (!asset)
    {
        ImGui::TextColored(pal.dangerText, "%s", TR("Missing model", "Falta el modelo"));
        ImGui::End();
        return;
    }

    if (!gesture && (ImGui::IsMouseClicked(0) || ImGui::IsAnyItemActive() || ImGui::GetIO().NavActive))
    {
        gestureStart = document;
    }

    changed = false;

    try
    {
        DrawToolbar(editor, *asset);
    }
    catch (const std::exception& e)
    {
        notice = e.what();
    }

    // Advance playback and evaluate current pose before rendering preview and graph
    StepPlayback(editor, *asset, dt);

    const ImVec2 contentAvail = ImGui::GetContentRegionAvail();

    if (editingGraph)
    {
        // Graph Mode: Full center graph workspace + collapsible right-hand 3D Preview + bottom Transport bar
        const float transportBarH = 38.0f;
        const float mainHeight = std::max(180.0f, contentAvail.y - transportBarH - 6.0f);
        const float previewWidth = showGraphPreview ? std::clamp(contentAvail.x * 0.32f, 260.0f, 460.0f) : 0.0f;
        const float graphWidth = showGraphPreview ? std::max(280.0f, contentAvail.x - previewWidth - 8.0f) : 0.0f;

        ImGui::BeginChild("##GraphWorkspace", {graphWidth, mainHeight}, ImGuiChildFlags_Borders);
        DrawGraph(editor, *asset);
        ImGui::EndChild();

        if (showGraphPreview)
        {
            ImGui::SameLine();
            ImGui::BeginChild("##character", {0.0f, mainHeight}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            try
            {
                DrawPreview(editor, *asset, ImGui::GetContentRegionAvail());
            }
            catch (const std::exception& e)
            {
                notice = e.what();
            }

            ImGui::EndChild();
        }

        DrawTransportBar(editor, *asset);
    }
    else
    {
        // Clip Mode: Left Inspector + Right 3D Preview + Draggable Vertical Splitter + Bottom Timeline
        const float splitterH = 6.0f;
        const float maxTimelineH = std::max(180.0f, contentAvail.y * 0.60f);
        timelineHeight = std::clamp(timelineHeight, 180.0f, maxTimelineH);

        const float topHeight = std::max(155.0f, contentAvail.y - timelineHeight - splitterH - 4.0f);
        const float inspectorWidth = std::clamp(contentAvail.x * 0.34f, 300.0f, 460.0f);

        ImGui::BeginChild("##inspector", {inspectorWidth, topHeight}, ImGuiChildFlags_Borders);
        DrawControls(editor, *asset);
        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::BeginChild("##character", {0.0f, topHeight}, ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        try
        {
            DrawPreview(editor, *asset, ImGui::GetContentRegionAvail());
        }
        catch (const std::exception& e)
        {
            notice = e.what();
        }

        ImGui::EndChild();

        // Draggable vertical splitter between Viewport and Timeline
        const ImVec2 splitPos = ImGui::GetCursorScreenPos();
        const float splitW = ImGui::GetContentRegionAvail().x;
        ImGui::InvisibleButton("##TimelineSplitter", {splitW, splitterH});
        const bool splitHovered = ImGui::IsItemHovered();
        const bool splitActive = ImGui::IsItemActive();

        if (splitHovered || splitActive)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }

        if (splitActive && ImGui::IsMouseDragging(0))
        {
            timelineHeight = std::clamp(timelineHeight - ImGui::GetIO().MouseDelta.y, 180.0f, maxTimelineH);
        }

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImU32 splitCol = ImGui::GetColorU32(splitActive   ? pal.accent
                                                  : splitHovered ? pal.accentHover
                                                                 : pal.borderSubtle);
        const float midY = splitPos.y + splitterH * 0.5f;
        draw->AddLine({splitPos.x, midY}, {splitPos.x + splitW, midY}, splitCol, splitHovered || splitActive ? 2.0f : 1.0f);

        // Center grip pill on splitter
        const float gripW = 36.0f;
        const float gripX = splitPos.x + (splitW - gripW) * 0.5f;
        draw->AddRectFilled({gripX, midY - 1.5f}, {gripX + gripW, midY + 1.5f}, splitCol, 1.5f);

        // Bottom Timeline dock (Transport controls are merged into DrawTimelineHeader)
        ImGui::BeginChild("##TimelineArea", {0.0f, 0.0f}, ImGuiChildFlags_Borders);
        DrawTimeline(editor, *asset);
        ImGui::EndChild();
    }

    if (changed && !gesture)
    {
        if (static_cast<int>(undo.size()) < savedUndoDepth)
        {
            savedUndoDepth = -1;
        }

        if (undo.size() >= ZealConstants::Animation::MaxUndoSteps)
        {
            undo.erase(undo.begin());
            savedUndoDepth = (savedUndoDepth > 0) ? (savedUndoDepth - 1) : -1;
        }

        undo.push_back(gestureStart);
        redo.clear();
        gesture = true;
    }

    if (!ImGui::IsMouseDown(0) && !ImGui::IsAnyItemActive())
    {
        gesture = false;
    }

    ImGui::End();
}
