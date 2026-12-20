#include "../Editor.h"
#include "EditorPanel.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../ScriptInspector.h"
#include "../ViewportInput.h"
#include "../../EngineRuntimeZeal/Debug.h"
#include "../../EngineRuntimeZeal/EngineAPI.h"
#include "../../EngineRuntimeZeal/Platform.h"
#include "../../EngineRuntimeZeal/SceneManager.h"
#include "../../EngineRuntimeZeal/ZealTime.h"

#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace ZealEditorUtil;
void Editor::DrawViewportPanel(float dt) {
    using namespace ZealUI;
    const auto pal = BuildPalette();
    // A scene accepted is prepared on the next frame.
    if (IsLoading())
        return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    const std::string title = PanelTitle("Scene", "Escena", "Scene");
    ImGui::Begin(title.c_str());
    ImGui::PopStyleVar();

    sceneOrigin = ImGui::GetCursorScreenPos();
    sceneSize = ImGui::GetContentRegionAvail();

    if (sceneSize.x < 1 || sceneSize.y < 1) {
        scriptInput.Reset();
        inputReader.ResetMouse();
        SyncCursorLock();
        ImGui::End();
        return;
    }
    const bool windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    auto& io = ImGui::GetIO();
    if (playing && playerController) {
        if (playerCaptured && (ImGui::IsKeyPressed(ImGuiKey_Escape) || paused ||
                               nativeWindow && !glfwGetWindowAttrib(nativeWindow, GLFW_FOCUSED)))
            ReleasePlayerInput();
        if (!paused && !playerCaptured && windowHovered && ImGui::IsMouseClicked(0) && !uiSystem.WantsMouseCapture())
            CapturePlayerInput();
        playerInput = PlayerInput{};
        playerInput.yaw = camera.yaw;
        if (playerCaptured && !paused) {
            if (nativeWindow) {
                double x = 0, y = 0;
                glfwGetCursorPos(nativeWindow, &x, &y);
                if (rawMouseReady) {
                    const float sensitivity = playerController->Settings().sensitivity;
                    camera.yaw += static_cast<float>(x - lastMouseX) * sensitivity;
                    camera.pitch =
                        std::clamp(camera.pitch - static_cast<float>(y - lastMouseY) * sensitivity, -89.f, 89.f);
                }
                lastMouseX = x;
                lastMouseY = y;
                rawMouseReady = true;
            }
            playerInput.yaw = camera.yaw;
            playerInput.move.x =
                (ImGui::IsKeyDown(ImGuiKey_D) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.f : 0.f);
            playerInput.move.y =
                (ImGui::IsKeyDown(ImGuiKey_W) ? 1.f : 0.f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.f : 0.f);
            playerInput.jumpPressed = ImGui::IsKeyPressed(ImGuiKey_Space, false);
            playerInput.crouch = io.KeyCtrl;
            playerInput.walk = io.KeyShift;
            if (ImGui::IsKeyPressed(ImGuiKey_F))
                ToggleFlashlight();
            if (ImGui::IsKeyPressed(ImGuiKey_R))
                playerController->Respawn();
        }
    } else {
        if (!ImGui::IsMouseDown(1))
            navigating = false;
        if (windowHovered && ImGui::IsMouseClicked(1))
            navigating = true;
        if (navigating) {
            camera.yaw += io.MouseDelta.x * .20f;
            camera.pitch = std::clamp(camera.pitch - io.MouseDelta.y * .20f, -89.f, 89.f);
            // Unity-style mouse wheel speed adjustment while flying with RMB held
            if (io.MouseWheel != 0.0f) {
                const float factor = io.MouseWheel > 0.0f ? 1.2f : (1.0f / 1.2f);
                camera.speed = std::clamp(camera.speed * factor, 0.5f, 100.0f);
                cameraSpeedHudTimer = 1.6f;
            }
            const auto forward = camera.Forward(), right = glm::normalize(glm::cross(forward, glm::vec3(0, 1, 0)));
            glm::vec3 movement(0);
            if (ImGui::IsKeyDown(ImGuiKey_W))
                movement += forward;
            if (ImGui::IsKeyDown(ImGuiKey_S))
                movement -= forward;
            if (ImGui::IsKeyDown(ImGuiKey_D))
                movement += right;
            if (ImGui::IsKeyDown(ImGuiKey_A))
                movement -= right;
            if (ImGui::IsKeyDown(ImGuiKey_E))
                movement.y += 1;
            if (ImGui::IsKeyDown(ImGuiKey_Q))
                movement.y -= 1;
            if (glm::length(movement) > .001f)
                camera.position += glm::normalize(movement) * camera.speed * (io.KeyShift ? 3.f : 1.f) * dt;
        }
        // Alt + Left-Mouse Orbit around selected object (or focal point 6m ahead)
        if (!playing && windowHovered && !navigating && io.KeyAlt && ImGui::IsMouseDragging(0) && !ImGuizmo::IsUsing()) {
            glm::vec3 pivot = camera.position + camera.Forward() * 6.0f;
            if (const GameObject* sel = scene.Find(selection.Active())) {
                pivot = glm::vec3(scene.WorldMatrix(sel->id)[3]);
            }
            const float dist = std::max(0.5f, glm::length(camera.position - pivot));
            camera.yaw += io.MouseDelta.x * 0.30f;
            camera.pitch = std::clamp(camera.pitch - io.MouseDelta.y * 0.30f, -89.0f, 89.0f);
            camera.position = pivot - camera.Forward() * dist;
        }
        if (windowHovered && !navigating && ImGui::IsMouseDragging(2)) {
            const auto right = glm::normalize(glm::cross(camera.Forward(), glm::vec3(0, 1, 0)));
            camera.position -= right * io.MouseDelta.x * .015f;
            camera.position += glm::vec3(0, 1, 0) * io.MouseDelta.y * .015f;
        }
        if (windowHovered && !navigating && io.MouseWheel != 0 && !ImGui::IsAnyItemActive())
            camera.position += camera.Forward() * io.MouseWheel * std::max(1.f, camera.speed * .3f);
        if (playing && windowHovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
            ToggleFlashlight();
    }

    // Allow Escape or losing window focus to release a script-requested cursor lock.
    if (scriptCursorLocked && (ImGui::IsKeyPressed(ImGuiKey_Escape) || paused ||
                               (nativeWindow != nullptr && !glfwGetWindowAttrib(nativeWindow, GLFW_FOCUSED)))) {
        scriptInput.SetCursorLocked(false);
        SyncCursorLock();
    }

    const bool cursorCaptured = playerCaptured || scriptCursorLocked;
    const bool viewportFocused = cursorCaptured || ImGui::IsWindowFocused();
    const bool gameReceivesInput =
        playing && !paused && !pendingPlayer.valid() && viewportFocused && !io.AppFocusLost && !io.WantTextInput &&
        !navigating && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    if (gameReceivesInput) {
        const ImVec2 sceneEnd(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
        const bool mouseInScene = windowHovered && ImGui::IsMouseHoveringRect(sceneOrigin, sceneEnd);
        const Vector2 viewportOrigin(sceneOrigin.x, sceneOrigin.y);
        scriptInput.Advance(inputReader.Sample(cursorCaptured || mouseInScene, viewportOrigin));
    } else {
        scriptInput.Reset();
        inputReader.ResetMouse();
    }

    const std::chrono::steady_clock::time_point simStart = std::chrono::steady_clock::now();
    TickPlay(dt);
    SyncCursorLock();
    if (!playing) {
        UpdateEditSkinPalettes();
    }
    const Scene& visibleScene = RenderScene();
    UpdateParticles(visibleScene, dt);
    const std::chrono::steady_clock::time_point simEnd = std::chrono::steady_clock::now();
    lastSimCpuMs = std::chrono::duration<float, std::milli>(simEnd - simStart).count();
    if (navMeshWorld.HasNavMesh()) {
        for (const GameObject& obj : visibleScene.objects) {
            if (obj.navMeshSurface && obj.navMeshSurface->enabled && obj.navMeshSurface->showDebugMesh &&
                visibleScene.IsVisible(obj.id)) {
                navMeshWorld.DrawDebugOverlay();
                break;
            }
        }
    }
    const uint32_t activeSelectedId = selection.Active();
    renderer.Resize(static_cast<int>(sceneSize.x), static_cast<int>(sceneSize.y));
    renderer.Draw(visibleScene, assets, camera, playing ? 0 : activeSelectedId, playing ? false : scene.view.showGrid,
                  &skinPalettes, &particleBatches);

    // Update and draw standalone Game UI overlay (interactive during Play, live preview in Edit mode)
    UIInputState uiInput{};
    if (playing && !cursorCaptured) {
        const ImVec2 sceneEnd(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
        uiInput.pointerValid = windowHovered && ImGui::IsMouseHoveringRect(sceneOrigin, sceneEnd);
        uiInput.mouseX = io.MousePos.x - sceneOrigin.x;
        uiInput.mouseY = io.MousePos.y - sceneOrigin.y;
        uiInput.mouseDown = ImGui::IsMouseDown(0);
        uiInput.mousePressed = ImGui::IsMouseClicked(0);
        uiInput.mouseReleased = ImGui::IsMouseReleased(0);
        if (viewportFocused && !io.WantTextInput) {
            uiInput.navPrev = ImGui::IsKeyPressed(ImGuiKey_UpArrow) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab));
            uiInput.navNext = ImGui::IsKeyPressed(ImGuiKey_DownArrow) || (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab));
            uiInput.navLeft = ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
            uiInput.navRight = ImGui::IsKeyPressed(ImGuiKey_RightArrow);
            uiInput.navSubmit = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Space);
        }
    }
    uiSystem.Update(playing ? playScene : scene, sceneSize.x, sceneSize.y, uiInput, playing);
    if (playing) {
        for (const std::string& action : uiSystem.TriggeredActions()) {
            if (action == "ui.resume") {
                paused = false;
                Time::SetChannelScale(TimeChannels::World, 1.0f);
            } else if (action == "ui.quicksave") {
                SaveData data;
                data.sceneKey = scenePath.empty() ? std::string("Unsaved") : scenePath.filename().u8string();
                data.summary = "Quick Save";
                data.SetVector3("cameraPos", Vector3(camera.position));
                if (SaveSystem::SaveSlot("quicksave", data)) {
                    Log("Game saved to slot 'quicksave'.");
                }
            }
        }
    }
    renderer.DrawGameUI(uiSystem.DrawList(), assets);
    if (!paused) {
        Debug::TickDraw(dt);
    }
    if (!playing && !sceneThumbCaptured && !scenePath.empty()) {
        CaptureActiveSceneThumbnail();
    }
    ImGui::Image(static_cast<ImTextureID>(renderer.ColorTexture()), sceneSize, {0, 1}, {1, 0});

    // Attach Drag & Drop and hover detection directly to the 3D scene image!
    const bool imageHovered = ImGui::IsItemHovered();
    if (!playing && imageHovered) {
        const ImGuiPayload* liveDrag = ImGui::GetDragDropPayload();
        if (liveDrag != nullptr && liveDrag->IsDataType(kAssetDragPayloadType) &&
            liveDrag->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
            const AssetDragPayload* asset = static_cast<const AssetDragPayload*>(liveDrag->Data);
            if (asset->kind == AssetKind::Material || asset->kind == AssetKind::Texture ||
                asset->kind == AssetKind::Script) {
                const int px = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
                const int py = renderer.Height() - 1 -
                               static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());
                const uint32_t hoverId = renderer.Pick(px, py);
                const GameObject* hoverObj = scene.Find(hoverId != 0 ? hoverId : selection.Active());
                const std::string badge = hoverObj
                                              ? (std::string(TR("Drop on: ", "Soltar en: ")) + hoverObj->name)
                                              : std::string(TR("No target object", "Sin objeto destino"));
                const ImVec2 bSz = ImGui::CalcTextSize(badge.c_str());
                const ImVec2 bMin{io.MousePos.x + 14.0f, io.MousePos.y + 18.0f};
                const ImVec2 bMax{bMin.x + bSz.x + 14.0f, bMin.y + bSz.y + 8.0f};
                ImDrawList* fdl = ImGui::GetForegroundDrawList();
                const ImU32 border = hoverObj ? IM_COL32(68, 224, 128, 255) : IM_COL32(238, 82, 83, 255);
                fdl->AddRectFilled(bMin, bMax, IM_COL32(20, 24, 32, 235), 4.0f);
                fdl->AddRect(bMin, bMax, border, 4.0f, 0, 1.5f);
                fdl->AddText({bMin.x + 7.0f, bMin.y + 4.0f}, IM_COL32(242, 245, 250, 255), badge.c_str());
            }
        }
    }
    if (!playing && ImGui::BeginDragDropTarget()) {
        const ImGuiPayload* unifiedPayload = ImGui::AcceptDragDropPayload(kAssetDragPayloadType);
        if (unifiedPayload != nullptr && unifiedPayload->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
            const AssetDragPayload* asset = static_cast<const AssetDragPayload*>(unifiedPayload->Data);
            const std::string keyStr(asset->key);
            const std::string tokenStr = (asset->guid[0] != '\0') ? std::string(asset->guid) : keyStr;
            if (asset->kind == AssetKind::Mesh) {
                AddMesh(keyStr, PlacementPoint(io.MousePos));
            } else if (asset->kind == AssetKind::Prefab) {
                AddPrefab(keyStr, PlacementPoint(io.MousePos));
            } else if (asset->kind == AssetKind::Scene) {
                OpenScene(assets.Path(keyStr));
            } else if (asset->kind == AssetKind::Texture || asset->kind == AssetKind::Material ||
                       asset->kind == AssetKind::Script) {
                // Assign directly to object under cursor (or currently selected object)
                const int px = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
                const int py = renderer.Height() - 1 -
                               static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());
                const uint32_t pickedId = renderer.Pick(px, py);
                const uint32_t targetId = pickedId != 0 ? pickedId : selection.Active();
                if (targetId != 0) {
                    if (asset->kind == AssetKind::Texture) {
                        if (AssignTextureToObject(targetId, tokenStr)) {
                            Notify("Texture assigned", ToastKind::Success, 2.0f);
                        }
                    } else if (asset->kind == AssetKind::Material) {
                        if (AssignMaterialToObject(targetId, 0, tokenStr)) {
                            Notify("Material assigned", ToastKind::Success, 2.0f);
                        }
                    } else if (asset->kind == AssetKind::Script) {
                        AttachScriptToObject(targetId, keyStr);
                    }
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    // Sleek Floating Top-Left Gizmo & View Toolbar Pill (matching mockup!)
    bool hudHovered = false;
    if (!playing) {
        const float hudWidth = snap ? 260.0f : 206.0f;
        const float hudHeight = 36.0f;
        const ImVec2 hudPos{sceneOrigin.x + 12.0f, sceneOrigin.y + 12.0f};
        ImGui::SetCursorScreenPos(hudPos);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, {pal.bgToolbar.x, pal.bgToolbar.y, pal.bgToolbar.z, 0.90f});
        ImGui::PushStyleColor(ImGuiCol_Border, pal.borderStrong);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6.0f, 4.0f});

        if (ImGui::BeginChild("##ViewportHUD", {hudWidth, hudHeight}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar)) {
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
                hudHovered = true;
            const ImVec2 btnSz{28.0f, 26.0f};
            if (RebelUI::IconButton("##HudMove", RebelUI::Icon::Move, TR("Move [W]", "Mover [W]"), btnSz,
                                    operation == ImGuizmo::TRANSLATE ? RebelUI::Kind::Primary
                                                                     : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::TRANSLATE;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudRot", RebelUI::Icon::Rotate, TR("Rotate [E]", "Rotar [E]"), btnSz,
                                    operation == ImGuizmo::ROTATE ? RebelUI::Kind::Primary : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::ROTATE;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudScale", RebelUI::Icon::Scale, TR("Scale [R]", "Escalar [R]"), btnSz,
                                    operation == ImGuizmo::SCALE ? RebelUI::Kind::Primary : RebelUI::Kind::Utility)) {
                operation = ImGuizmo::SCALE;
            }

            // Vertical divider
            ImGui::SameLine(0.0f, 6.0f);
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddLine({sp.x, sp.y + 3.0f}, {sp.x, sp.y + 23.0f},
                                                    ImGui::GetColorU32(pal.borderStrong));
                ImGui::Dummy({1.0f, 26.0f});
            }
            ImGui::SameLine(0.0f, 6.0f);

            if (RebelUI::IconButton("##HudSpace", local ? RebelUI::Icon::Local : RebelUI::Icon::World,
                                    local ? TR("Space: Local (click for World)", "Espacio: Local (clic para Mundo)")
                                          : TR("Space: World (click for Local)", "Espacio: Mundo (clic para Local)"),
                                    btnSz, RebelUI::Kind::Utility, local)) {
                local = !local;
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudSnap", RebelUI::Icon::Snap, TR("Toggle Snapping", "Alternar ajuste (Snap)"),
                                    btnSz, RebelUI::Kind::Utility, snap)) {
                snap = !snap;
            }
            if (snap) {
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(44.0f);
                ImGui::DragFloat("##HUD_Snap", &snapValue, 0.1f, 0.1f, 100.0f, "%.1f");
            }
            ImGui::SameLine(0.0f, 3.0f);
            if (RebelUI::IconButton("##HudGrid", RebelUI::Icon::Grid, TR("Toggle Grid", "Alternar rejilla"), btnSz,
                                    RebelUI::Kind::Utility, scene.view.showGrid)) {
                const SceneView beforeView = scene.view;
                scene.view.showGrid = !scene.view.showGrid;
                PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                    "Toggle Grid", std::nullopt, std::nullopt, beforeView, scene.view, 0ULL));
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    }

    if (playing && playerController) {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 center(sceneOrigin.x + sceneSize.x * .5f, sceneOrigin.y + sceneSize.y * .5f);
        draw->AddLine({center.x - 5, center.y}, {center.x + 5, center.y}, IM_COL32(240, 245, 240, 220));
        draw->AddLine({center.x, center.y - 5}, {center.x, center.y + 5}, IM_COL32(240, 245, 240, 220));
        const std::string status =
            std::string(playerCaptured ? "FPS" : TR("Click to control", "Clic para controlar")) + "  |  " +
            (playerController->Grounded() ? TR("Ground", "Suelo") : TR("Airborne", "Aire")) + "  |  " +
            (playerController->Crouched() ? TR("Crouched", "Agachado") : TR("Standing", "De pie"));
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 12}, IM_COL32(245, 245, 235, 255), status.c_str());
    }

    const bool hovered = imageHovered && !hudHovered;
    auto* object = scene.Find(selection.Active());
    if (object && !navigating && !playing && !IsObjectLockedByOther(object->id)) {
        const auto view = camera.View(), projection = camera.Projection(sceneSize.x / sceneSize.y);
        auto matrix = scene.WorldMatrix(object->id);
        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(sceneOrigin.x, sceneOrigin.y, sceneSize.x, sceneSize.y);
        const float amount = operation == ImGuizmo::ROTATE ? 15.f : snapValue;
        const float steps[] = {amount, amount, amount};
        const bool changed = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation,
                                                  local ? ImGuizmo::LOCAL : ImGuizmo::WORLD, glm::value_ptr(matrix),
                                                  nullptr, snap ? steps : nullptr);
        const bool usingGizmo = ImGuizmo::IsUsing();
        if (changed) {
            const std::optional<Transform> localTransform = scene.LocalTransformFromWorld(*object, matrix);

            if (localTransform) {
                const Transform beforeTransform = object->transform;
                SetTransformCommand collabCommand{};
                collabCommand.objectId = object->id;
                collabCommand.localTransform = *localTransform;
                ApplySetTransform(scene, collabCommand);
                SendTransformToCollab(object->id, object->transform);

                const char* verb = (operation == ImGuizmo::ROTATE)
                                       ? "Rotate "
                                       : ((operation == ImGuizmo::SCALE) ? "Scale " : "Move ");
                const uint32_t opTag = (operation == ImGuizmo::ROTATE)
                                           ? 2u
                                           : ((operation == ImGuizmo::SCALE) ? 3u : 1u);
                std::vector<EditTransformCommand::Entry> entries;
                entries.push_back({object->id, beforeTransform, object->transform});
                PushExecutedCommand(std::make_unique<EditTransformCommand>(
                    std::string(verb) + object->name, std::move(entries),
                    CommandHistory::MakeMergeKey(object->id, opTag)));
            } else {
                Log("Cannot apply this transform under the current parent.");
            }
        }
        if (!usingGizmo && gizmoWasUsing) {
            history.BreakMergeChain();
        }
        gizmoWasUsing = usingGizmo;
    } else
        gizmoWasUsing = false;

    uint32_t helperHit = 0;

    if (!playing && scene.view.showHelpers) {
        const auto vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y}, true);
        for (const auto& helper : scene.objects) {
            if ((!helper.light && !helper.camera) || !scene.IsVisible(helper.id))
                continue;
            const auto clip = vp * scene.WorldMatrix(helper.id) * glm::vec4(0, 0, 0, 1);
            if (clip.w <= 0)
                continue;
            const auto ndc = glm::vec3(clip) / clip.w;
            if (std::abs(ndc.x) > 1 || std::abs(ndc.y) > 1 || ndc.z < -1 || ndc.z > 1)
                continue;
            const ImVec2 point(sceneOrigin.x + (ndc.x + 1) * .5f * sceneSize.x,
                               sceneOrigin.y + (1 - ndc.y) * .5f * sceneSize.y);
            const bool light = helper.light.has_value();
            const ImU32 color = light ? IM_COL32(255, 209, 99, 255) : IM_COL32(107, 193, 241, 255);
            draw->AddCircleFilled(point, 11, IM_COL32(18, 21, 28, 225));
            draw->AddCircle(point, 11, color, 18, 1.2f);
            RebelUI::DrawIcon(*draw, light ? RebelUI::Icon::Light : RebelUI::Icon::Camera, point, 12.0f, color);
            const float dx = io.MousePos.x - point.x, dy = io.MousePos.y - point.y;
            if (hovered && dx * dx + dy * dy < 144.f)
                helperHit = helper.id;
        }
        draw->PopClipRect();
    }

    if (!playing && showColliders)
        DrawCollisionHelpers();
    if (!playing)
        DrawCollabOverlays(glfwGetTime());

    // Top-right Orientation Gizmo (ImGuizmo::ViewManipulate) for quick Top/Front/Side camera snapping
    bool viewCubeHovered = false;
    if (!playing && sceneSize.x > 260.0f && sceneSize.y > 200.0f) {
        const float cubeSz = 88.0f;
        const ImVec2 cubePos{sceneOrigin.x + sceneSize.x - cubeSz - 10.0f, sceneOrigin.y + 10.0f};
        glm::mat4 viewMat = camera.View();
        glm::mat4 prevViewMat = viewMat;
        float pivotDist = 6.0f;
        glm::vec3 pivot = camera.position + camera.Forward() * pivotDist;
        if (const GameObject* sel = scene.Find(selection.Active())) {
            pivot = glm::vec3(scene.WorldMatrix(sel->id)[3]);
            pivotDist = std::max(1.0f, glm::length(camera.position - pivot));
        }
        ImGuizmo::SetDrawlist();
        ImGuizmo::ViewManipulate(glm::value_ptr(viewMat), pivotDist, cubePos, {cubeSz, cubeSz},
                                 IM_COL32(18, 22, 30, 145));
        viewCubeHovered = ImGuizmo::IsViewManipulateHovered() || ImGuizmo::IsUsingViewManipulate();
        if (viewMat != prevViewMat) {
            const glm::mat4 invView = glm::inverse(viewMat);
            const glm::vec3 newPos = glm::vec3(invView[3]);
            const glm::vec3 fwd = glm::normalize(-glm::vec3(invView[2]));
            camera.position = newPos;
            camera.pitch = std::clamp(glm::degrees(std::asin(std::clamp(fwd.y, -1.0f, 1.0f))), -89.0f, 89.0f);
            camera.yaw = glm::degrees(std::atan2(fwd.z, fwd.x));
        }
    }

    // Marquee (box) multi-selection & single-click picking
    if (!playing && !io.KeyAlt && !navigating && !viewCubeHovered && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
        if (hovered && ImGui::IsMouseClicked(0)) {
            marqueeActive = true;
            marqueeStart = io.MousePos;
            marqueeEnd = io.MousePos;
        }
    }
    if (marqueeActive) {
        if (ImGui::IsMouseDown(0)) {
            marqueeEnd = io.MousePos;
            const float dragDist = std::hypot(marqueeEnd.x - marqueeStart.x, marqueeEnd.y - marqueeStart.y);
            if (dragDist > 5.0f) {
                const ImVec2 rMin{std::min(marqueeStart.x, marqueeEnd.x), std::min(marqueeStart.y, marqueeEnd.y)};
                const ImVec2 rMax{std::max(marqueeStart.x, marqueeEnd.x), std::max(marqueeStart.y, marqueeEnd.y)};
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(rMin, rMax, ImGui::GetColorU32({pal.accent.x, pal.accent.y, pal.accent.z, 0.16f}),
                                  2.0f);
                dl->AddRect(rMin, rMax, ImGui::GetColorU32(pal.accentHover), 2.0f, 0, 1.4f);
            }
        } else {
            marqueeActive = false;
            const float dragDist = std::hypot(marqueeEnd.x - marqueeStart.x, marqueeEnd.y - marqueeStart.y);
            if (dragDist > 5.0f) {
                // Box multi-select all visible unlocked objects whose projected center lies inside the marquee
                const ImVec2 rMin{std::min(marqueeStart.x, marqueeEnd.x), std::min(marqueeStart.y, marqueeEnd.y)};
                const ImVec2 rMax{std::max(marqueeStart.x, marqueeEnd.x), std::max(marqueeStart.y, marqueeEnd.y)};
                const glm::mat4 vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
                std::vector<uint32_t> boxed = io.KeyCtrl ? ActiveSelection() : std::vector<uint32_t>{};
                for (const GameObject& candidate : scene.objects) {
                    if (!scene.IsVisible(candidate.id) || IsObjectLockedByOther(candidate.id)) continue;
                    const glm::vec4 clip = vp * scene.WorldMatrix(candidate.id) * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                    if (clip.w <= 0.0001f) continue;
                    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
                    if (ndc.z < -1.0f || ndc.z > 1.0f) continue;
                    const float sx = sceneOrigin.x + (ndc.x + 1.0f) * 0.5f * sceneSize.x;
                    const float sy = sceneOrigin.y + (1.0f - ndc.y) * 0.5f * sceneSize.y;
                    if (sx >= rMin.x && sx <= rMax.x && sy >= rMin.y && sy <= rMax.y) {
                        boxed.push_back(candidate.id);
                    }
                }
                selection.SetSelection(boxed);
            } else if (hovered) {
                const int x = static_cast<int>((io.MousePos.x - sceneOrigin.x) / sceneSize.x * renderer.Width());
                const int y = renderer.Height() - 1 -
                              static_cast<int>((io.MousePos.y - sceneOrigin.y) / sceneSize.y * renderer.Height());
                const uint32_t picked = helperHit ? helperHit : renderer.Pick(x, y);
                if (picked != 0 && IsObjectLockedByOther(picked)) {
                    const auto owner = CollabLockOwnerInfo(picked);
                    Log("Collab: object is locked by " + (owner ? owner->name : std::string("another user")) + ".");
                } else {
                    if (io.KeyCtrl && picked != 0) {
                        ToggleSelection(picked);
                    } else {
                        SelectSingle(picked);
                    }
                }
            }
        }
    }

    // Play Mode visual border & badge so user always knows edits won't persist
    if (playing && Preferences().playModeTintEnabled) {
        const ImVec4 tint = MixColor(Preferences().playModeTint, {1.0f, 1.0f, 1.0f, 1.0f}, 0.25f, 1.0f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y},
                    ImGui::GetColorU32(tint), 0.0f, 0, 3.0f);
        const char* playTag = paused ? TR("PLAY MODE (PAUSED)", "MODO PLAY (PAUSA)")
                                     : TR("PLAY MODE — Ctrl+P to Stop", "MODO PLAY — Ctrl+P para detener");
        const ImVec2 tSz = ImGui::CalcTextSize(playTag);
        const ImVec2 pMin{sceneOrigin.x + (sceneSize.x - tSz.x - 18.0f) * 0.5f, sceneOrigin.y + 10.0f};
        const ImVec2 pMax{pMin.x + tSz.x + 18.0f, pMin.y + 22.0f};
        dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32({Preferences().playModeTint.x, Preferences().playModeTint.y,
                                                          Preferences().playModeTint.z, 0.88f}),
                          5.0f);
        dl->AddText({pMin.x + 9.0f, pMin.y + 3.0f}, IM_COL32(248, 250, 252, 255), playTag);
    }

    // Temporary camera speed indicator when adjusting fly speed with RMB + Mouse Wheel
    if (!playing && cameraSpeedHudTimer > 0.0f) {
        char speedBuf[48];
        std::snprintf(speedBuf, sizeof(speedBuf), "%s: %.1f", TR("Camera Speed", "Vel. cámara"), camera.speed);
        const ImVec2 sSz = ImGui::CalcTextSize(speedBuf);
        const ImVec2 pMin{sceneOrigin.x + (sceneSize.x - sSz.x - 20.0f) * 0.5f, sceneOrigin.y + 16.0f};
        const ImVec2 pMax{pMin.x + sSz.x + 20.0f, pMin.y + 24.0f};
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pMin, pMax, IM_COL32(18, 22, 30, 220), 6.0f);
        dl->AddRect(pMin, pMax, ImGui::GetColorU32(pal.accentBorder), 6.0f, 0, 1.0f);
        dl->AddText({pMin.x + 10.0f, pMin.y + 4.0f}, IM_COL32(245, 247, 250, 255), speedBuf);
    }

    PublishCollabPresence(glfwGetTime(), hovered);

    if (!playing && hovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
        FocusSelection();
    if (!playing) {
        const char* hint = TR("RMB+WASD: Fly (Wheel: Speed) | Alt+LMB: Orbit | Drag: Box Select | F: Frame | End: Floor",
                              "Clic der.+WASD: Volar (Rueda: Vel.) | Alt+Izq: Orbitar | Arrastrar: Caja | F: Enfocar | Fin: Suelo");
        const ImVec2 hSz = ImGui::CalcTextSize(hint);
        const ImVec2 pillMin{sceneOrigin.x + 12.0f, sceneOrigin.y + sceneSize.y - 30.0f};
        const ImVec2 pillMax{pillMin.x + hSz.x + 18.0f, pillMin.y + 22.0f};
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pillMin, pillMax, ImGui::GetColorU32({pal.bgMenu.x, pal.bgMenu.y, pal.bgMenu.z, 0.78f}),
                            5.0f);
        draw->AddText({pillMin.x + 9.0f, pillMin.y + 3.0f}, ImGui::GetColorU32(pal.textSecondary), hint);
    }
    ImGui::End();
}


void Editor::DrawCollisionHelpers() {
    const uint32_t activeId = selection.Active();
    const auto* object = scene.Find(activeId);
    if (!object || !scene.IsVisible(activeId))
        return;
    if (!object->collider && !object->player)
        return;
    const auto vp = camera.Projection(sceneSize.x / sceneSize.y) * camera.View();
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(sceneOrigin, {sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y}, true);
    auto line = [&](glm::vec3 a, glm::vec3 b, ImU32 color) {
        auto ca = vp * glm::vec4(a, 1), cb = vp * glm::vec4(b, 1);
        const float da = ca.z + ca.w, db = cb.z + cb.w;
        if (da <= 0 && db <= 0)
            return;
        if (da <= 0)
            ca = glm::mix(ca, cb, da / (da - db));
        else if (db <= 0)
            cb = glm::mix(cb, ca, db / (db - da));
        if (ca.w <= .00001f || cb.w <= .00001f)
            return;
        const auto na = glm::vec3(ca) / ca.w, nb = glm::vec3(cb) / cb.w;
        draw->AddLine({sceneOrigin.x + (na.x + 1) * .5f * sceneSize.x, sceneOrigin.y + (1 - na.y) * .5f * sceneSize.y},
                      {sceneOrigin.x + (nb.x + 1) * .5f * sceneSize.x, sceneOrigin.y + (1 - nb.y) * .5f * sceneSize.y},
                      color, 1.5f);
    };
    const auto world = scene.WorldMatrix(activeId);
    if (object->collider && object->collider->enabled) {
        const auto& collider = *object->collider;
        glm::vec3 minimum(-.5f), maximum(.5f);
        if ((collider.useMeshBounds || collider.type == ColliderType::Mesh) && !object->mesh.empty()) {
            const auto& mesh = assets.GetModel(object->mesh);
            minimum = mesh.Min();
            maximum = mesh.Max();
        }
        if (collider.type == ColliderType::Box && !collider.useMeshBounds) {
            minimum = collider.center - collider.size * .5f;
            maximum = collider.center + collider.size * .5f;
        } else {
            minimum += collider.center;
            maximum += collider.center;
        }
        glm::vec3 points[8];
        for (int i = 0; i < 8; ++i)
            points[i] = glm::vec3(world * glm::vec4((i & 1) ? maximum.x : minimum.x, (i & 2) ? maximum.y : minimum.y,
                                                    (i & 4) ? maximum.z : minimum.z, 1));
        const auto color =
            collider.type == ColliderType::Box ? IM_COL32(99, 255, 151, 230) : IM_COL32(255, 207, 99, 230);
        for (int i = 0; i < 8; ++i)
            for (int bit = 1; bit <= 4; bit *= 2)
                if (!(i & bit))
                    line(points[i], points[i | bit], color);
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 36}, color,
                      collider.type == ColliderType::Box ? "Box Collider" : "Mesh Collider: mesh bounds");
    }
    if (object->player && object->player->enabled) {
        const auto& p = *object->player;
        const auto feet = glm::vec3(world[3]);
        const ImU32 color = IM_COL32(100, 205, 255, 230);
        for (const float h : {p.radius, p.height - p.radius})
            for (int i = 0; i < 32; ++i) {
                const float a = i * 6.2831853f / 32, b = (i + 1) * 6.2831853f / 32;
                line(feet + glm::vec3(p.radius * std::cos(a), h, p.radius * std::sin(a)),
                     feet + glm::vec3(p.radius * std::cos(b), h, p.radius * std::sin(b)), color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int side : {-1, 1}) {
                glm::vec3 offset(0);
                offset[axis == 0 ? 0 : 2] = side * p.radius;
                line(feet + offset + glm::vec3(0, p.radius, 0), feet + offset + glm::vec3(0, p.height - p.radius, 0),
                     color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int upper = 0; upper < 2; ++upper)
                for (int i = 0; i < 16; ++i) {
                    const float a = i * 3.14159265f / 16, b = (i + 1) * 3.14159265f / 16;
                    auto point = [&](float angle) {
                        glm::vec3 v(0);
                        v[axis == 0 ? 0 : 2] = p.radius * std::cos(angle);
                        v.y = (upper ? p.height - p.radius : p.radius) + (upper ? 1 : -1) * p.radius * std::sin(angle);
                        return feet + v;
                    };
                    line(point(a), point(b), color);
                }
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 56}, color, "Player: standing capsule (meters)");
    }
    draw->PopClipRect();
}

namespace
{
    class ViewportPanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "Viewport"; }
        const char* Name() const override { return ZealUI::TR("Viewport", "Escena 3D"); }
        bool CanClose() const override { return false; }
        void Draw(Editor& editor, float dt) override { editor.DrawViewportPanel(dt); }
    };
}

std::unique_ptr<EditorPanel> CreateViewportPanel() { return std::make_unique<ViewportPanel>(); }