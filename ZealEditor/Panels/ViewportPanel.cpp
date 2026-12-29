#include "../../EngineRuntimeZeal/ZealConstants.h"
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
                    const GameSettings& gs = SaveSystem::ActiveSettings();
                    const float sensitivity = std::clamp(gs.mouseSensitivity, 0.01f, 2.0f);
                    const float ySign = gs.invertY ? 1.0f : -1.0f;
                    const float dx = static_cast<float>(x - lastMouseX);
                    const float dy = static_cast<float>(y - lastMouseY);
                    pendingCameraRigInput.lookDelta = { dx, dy };
                    pendingCameraRigInput.inputActive = true;
                    if (!cameraRigWorld.HasActiveCamera(playScene)) {
                        camera.yaw += dx * sensitivity;
                        camera.pitch =
                            std::clamp(camera.pitch + dy * sensitivity * ySign, -89.f, 89.f);
                    }
                } else {
                    pendingCameraRigInput = {};
                }
                lastMouseX = x;
                lastMouseY = y;
                rawMouseReady = true;
            }
            const InputSample& stickSample = scriptInput.Current();
            if (stickSample.hasGamepad && glm::length(glm::vec2(stickSample.rightStick.x, stickSample.rightStick.y)) > 0.05f) {
                pendingCameraRigInput.lookDelta += glm::vec2(stickSample.rightStick.x, -stickSample.rightStick.y) * (dt * 600.0f);
                pendingCameraRigInput.inputActive = true;
            }
            auto ensureAction = [this](const char* name, std::initializer_list<InputButton> defaults) {
                if (!scriptInput.HasAction(name)) {
                    scriptInput.BindAction(name, defaults);
                }
            };
            ensureAction("MoveForward", {Key::W});
            ensureAction("MoveBackward", {Key::S});
            ensureAction("MoveLeft", {Key::A});
            ensureAction("MoveRight", {Key::D});
            ensureAction("Jump", {Key::Space, GamepadButton::South});
            ensureAction("Crouch", {Key::LeftControl, Key::C});
            ensureAction("Walk", {Key::LeftShift});
            ensureAction("Flashlight", {Key::F});

            const InputSample& cur = scriptInput.Current();
            const InputSample& prev = scriptInput.Previous();
            playerInput.yaw = camera.yaw;
            playerInput.move.x = (scriptInput.IsActionHeld(cur, "MoveRight") ? 1.f : 0.f) -
                                 (scriptInput.IsActionHeld(cur, "MoveLeft") ? 1.f : 0.f);
            playerInput.move.y = (scriptInput.IsActionHeld(cur, "MoveForward") ? 1.f : 0.f) -
                                 (scriptInput.IsActionHeld(cur, "MoveBackward") ? 1.f : 0.f);
            if (cur.hasGamepad && glm::length(playerInput.move) < 0.01f) {
                playerInput.move.x = cur.leftStick.x;
                playerInput.move.y = cur.leftStick.y;
            }
            playerInput.jumpPressed = scriptInput.IsActionHeld(cur, "Jump") && !scriptInput.IsActionHeld(prev, "Jump");
            playerInput.crouch = scriptInput.IsActionHeld(cur, "Crouch");
            playerInput.walk = scriptInput.IsActionHeld(cur, "Walk");
            if (scriptInput.IsActionHeld(cur, "Flashlight") && !scriptInput.IsActionHeld(prev, "Flashlight"))
                ToggleFlashlight();
            if (ImGui::IsKeyPressed(ImGuiKey_R))
                playerController->Respawn();
        }
    } else if (!playing || playCameraId == 0) {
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
            camera.yaw += io.MouseDelta.x * ZealConstants::Editor::Viewport::MouseSensitivity;
            camera.pitch = std::clamp(camera.pitch - io.MouseDelta.y * ZealConstants::Editor::Viewport::MouseSensitivity, -ZealConstants::Camera::PitchLimitDegrees, ZealConstants::Camera::PitchLimitDegrees);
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
    } else {
        navigating = false;
        if (windowHovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))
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
        if (!playerController) {
            const InputSample& cur = scriptInput.Current();
            pendingCameraRigInput = {};
            if (scriptCursorLocked || (mouseInScene && ImGui::IsMouseDown(1))) {
                pendingCameraRigInput.lookDelta = { cur.mouseDelta.x, cur.mouseDelta.y };
                pendingCameraRigInput.inputActive = true;
            }
            if (cur.hasGamepad && glm::length(glm::vec2(cur.rightStick.x, cur.rightStick.y)) > 0.05f) {
                pendingCameraRigInput.lookDelta += glm::vec2(cur.rightStick.x, -cur.rightStick.y) * (dt * 600.0f);
                pendingCameraRigInput.inputActive = true;
            }
        }
    } else {
        scriptInput.Reset();
        inputReader.ResetMouse();
        pendingCameraRigInput = {};
    }

    const std::chrono::steady_clock::time_point simStart = std::chrono::steady_clock::now();
    TickPlay(dt);
    SyncCursorLock();
    if (!playing) {
        const auto animationStart = std::chrono::steady_clock::now();
        UpdateEditSkinPalettes();
        animationCpuMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - animationStart).count();
    }
    const Scene& visibleScene = RenderScene();
    if (!playing) {
        UpdateParticles(visibleScene, dt);
    }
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
    EditorCamera drawCam = camera;
    if (!playing && soloVirtualCameraId != 0) {
        if (const GameObject* soloObj = scene.Find(soloVirtualCameraId);
            soloObj && soloObj->virtualCamera && soloObj->virtualCamera->enabled) {
            const float soloAspect = sceneSize.x / std::max(1.0f, sceneSize.y);
            const CameraPose soloPose = CameraRigWorld::PreviewPose(scene, soloObj->id, soloAspect);
            drawCam.SetFromPose(soloPose.position, soloPose.orientation);
            drawCam.fov = soloPose.fov;
            drawCam.nearPlane = soloPose.nearPlane;
            drawCam.farPlane = soloPose.farPlane;
            drawCam.focusDistance = soloPose.focusDistance;
            drawCam.aperture = soloPose.aperture;
        } else {
            soloVirtualCameraId = 0;
        }
    }
    renderer.Draw(visibleScene, assets, drawCam, (playing || soloVirtualCameraId != 0) ? 0 : activeSelectedId,
                  (playing || soloVirtualCameraId != 0) ? false : scene.view.showGrid,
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
                ImGui::DragFloat("##HUD_Snap", &snapValue, ZealConstants::Editor::ViewportPanel::StepSnap, ZealConstants::Editor::ViewportPanel::MinSnap, ZealConstants::Editor::ViewportPanel::MaxSnap, "%.1f");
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
    const bool selectedIsUI = object && (object->rectTransform.has_value() || object->uiCanvas.has_value());
    if (object && !selectedIsUI && !navigating && !playing && !IsObjectLockedByOther(object->id)) {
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
    DrawCameraRigOverlays();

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
            camera.pitch = std::clamp(glm::degrees(std::asin(std::clamp(fwd.y, -1.0f, 1.0f))), -ZealConstants::Camera::PitchLimitDegrees, ZealConstants::Camera::PitchLimitDegrees);
            camera.yaw = glm::degrees(std::atan2(fwd.z, fwd.x));
        }
    }

    // 2D UI Overlay Manipulator (outline, anchors, pivot, 8 resize handles + drag-to-move with single Undo)
    bool uiManipulatorCaptured = false;
    if (!playing) {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 clipMax(sceneOrigin.x + sceneSize.x, sceneOrigin.y + sceneSize.y);
        draw->PushClipRect(sceneOrigin, clipMax, true);

        const float localMouseX = io.MousePos.x - sceneOrigin.x;
        const float localMouseY = io.MousePos.y - sceneOrigin.y;

        // Finish or update an active UI drag gesture
        if (uiDragHandle >= 0) {
            GameObject* dragObj = scene.Find(uiDragObjectId);
            if (!dragObj || !dragObj->rectTransform || !ImGui::IsMouseDown(0) || IsObjectLockedByOther(uiDragObjectId)) {
                if (dragObj && dragObj->rectTransform && !uiDragBeforeJson.empty()) {
                    const bool changed = (dragObj->rectTransform->anchoredPosition != uiDragStartPos) ||
                                         (dragObj->rectTransform->sizeDelta != uiDragStartSize);
                    if (changed) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({dragObj->id, uiDragBeforeJson, Scene::EncodeObjectJson(*dragObj)});
                        const std::string verb = (uiDragHandle == 0) ? "Move UI " : "Resize UI ";
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(
                            verb + dragObj->name, std::move(deltas), 0ULL));
                        SendObjectToCollab(dragObj->id);
                    }
                }
                uiDragHandle = -1;
                uiDragObjectId = 0;
                uiDragBeforeJson.clear();
            } else {
                uiManipulatorCaptured = true;
                RectTransformComponent& rt = *dragObj->rectTransform;
                const float invScale = 1.0f / std::max(0.001f, uiDragScale);
                const float dx = (io.MousePos.x - uiDragStartMouse.x) * invScale;
                const float dy = (io.MousePos.y - uiDragStartMouse.y) * invScale;
                const float snapStep = snap ? std::max(1.0f, snapValue) : 0.0f;
                auto applySnap = [snapStep](float v) {
                    return snapStep > 0.0f ? std::round(v / snapStep) * snapStep : v;
                };

                if (uiDragHandle == 0) {
                    rt.anchoredPosition.x = applySnap(uiDragStartPos.x + dx);
                    rt.anchoredPosition.y = applySnap(uiDragStartPos.y + dy);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                } else {
                    const bool hasLeft   = (uiDragHandle == 1 || uiDragHandle == 7 || uiDragHandle == 8);
                    const bool hasRight  = (uiDragHandle == 3 || uiDragHandle == 4 || uiDragHandle == 5);
                    const bool hasTop    = (uiDragHandle == 1 || uiDragHandle == 2 || uiDragHandle == 3);
                    const bool hasBottom = (uiDragHandle == 5 || uiDragHandle == 6 || uiDragHandle == 7);

                    const float startW = uiDragStartRect.width * invScale;
                    const float startH = uiDragStartRect.height * invScale;
                    constexpr float kMinSize = 4.0f;

                    float dW = 0.0f;
                    float dH = 0.0f;
                    float dPosX = 0.0f;
                    float dPosY = 0.0f;

                    if (hasLeft) {
                        dW = std::max(kMinSize - startW, applySnap(-dx));
                        dPosX = -dW * (1.0f - rt.pivot.x);
                    } else if (hasRight) {
                        dW = std::max(kMinSize - startW, applySnap(dx));
                        dPosX = dW * rt.pivot.x;
                    }
                    if (hasTop) {
                        dH = std::max(kMinSize - startH, applySnap(-dy));
                        dPosY = -dH * (1.0f - rt.pivot.y);
                    } else if (hasBottom) {
                        dH = std::max(kMinSize - startH, applySnap(dy));
                        dPosY = dH * rt.pivot.y;
                    }

                    rt.sizeDelta.x = uiDragStartSize.x + dW;
                    rt.sizeDelta.y = uiDragStartSize.y + dH;
                    rt.anchoredPosition.x = uiDragStartPos.x + dPosX;
                    rt.anchoredPosition.y = uiDragStartPos.y + dPosY;
                }
                dirty = true;
            }
        }

        // Draw selection outline, anchors, pivot, and 8 resize handles for selected UI RectTransform
        if (object && object->rectTransform && object->rectTransform->enabled && scene.IsVisible(object->id)) {
            if (const std::optional<UILayoutEntry> entry = uiSystem.GetLayoutEntry(object->id)) {
                const RectTransformComponent& rt = *object->rectTransform;
                const UIRect& r = entry->rect;
                const ImVec2 pMin(sceneOrigin.x + r.x, sceneOrigin.y + r.y);
                const ImVec2 pMax(sceneOrigin.x + r.x + r.width, sceneOrigin.y + r.y + r.height);
                const ImVec2 pMid((pMin.x + pMax.x) * 0.5f, (pMin.y + pMax.y) * 0.5f);

                // Selection outline
                const ImU32 outlineCol = IM_COL32(64, 232, 238, 255);
                const ImU32 fillCol = IM_COL32(64, 232, 238, 24);
                draw->AddRectFilled(pMin, pMax, fillCol);
                draw->AddRect(pMin, pMax, outlineCol, 0.0f, 0, 1.6f);

                // Anchor markers on parent rect
                const UIRect& pr = entry->parentRect;
                const ImVec2 aMin(sceneOrigin.x + pr.x + pr.width * rt.anchorMin.x,
                                  sceneOrigin.y + pr.y + pr.height * rt.anchorMin.y);
                const ImVec2 aMax(sceneOrigin.x + pr.x + pr.width * rt.anchorMax.x,
                                  sceneOrigin.y + pr.y + pr.height * rt.anchorMax.y);
                const ImU32 anchorCol = IM_COL32(255, 200, 75, 230);
                if (glm::distance(rt.anchorMin, rt.anchorMax) > 0.001f) {
                    draw->AddRect(aMin, aMax, IM_COL32(255, 200, 75, 130), 0.0f, 0, 1.0f);
                }
                auto drawDiamond = [&](ImVec2 c, float rad) {
                    const ImVec2 pts[4] = {{c.x, c.y - rad}, {c.x + rad, c.y}, {c.x, c.y + rad}, {c.x - rad, c.y}};
                    draw->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], anchorCol);
                };
                drawDiamond(aMin, 4.5f);
                if (glm::distance(rt.anchorMin, rt.anchorMax) > 0.001f) {
                    drawDiamond(aMax, 4.5f);
                }

                // Pivot indicator
                const ImVec2 pivotPt(pMin.x + r.width * rt.pivot.x, pMin.y + r.height * rt.pivot.y);
                draw->AddCircle(pivotPt, 5.0f, IM_COL32(255, 255, 255, 235), 16, 1.4f);
                draw->AddCircleFilled(pivotPt, 2.0f, outlineCol);

                // 8 resize handles: 1=TL, 2=T, 3=TR, 4=R, 5=BR, 6=B, 7=BL, 8=L
                const ImVec2 handles[8] = {
                    {pMin.x, pMin.y}, {pMid.x, pMin.y}, {pMax.x, pMin.y}, {pMax.x, pMid.y},
                    {pMax.x, pMax.y}, {pMid.x, pMax.y}, {pMin.x, pMax.y}, {pMin.x, pMid.y}
                };
                const ImGuiMouseCursor cursors[8] = {
                    ImGuiMouseCursor_ResizeNWSE, ImGuiMouseCursor_ResizeNS, ImGuiMouseCursor_ResizeNESW,
                    ImGuiMouseCursor_ResizeEW, ImGuiMouseCursor_ResizeNWSE, ImGuiMouseCursor_ResizeNS,
                    ImGuiMouseCursor_ResizeNESW, ImGuiMouseCursor_ResizeEW
                };

                int hoveredHandle = -1;
                constexpr float kHandleDrawHalf = 4.0f;
                constexpr float kHandleHitHalf = 7.0f;
                for (int h = 0; h < 8; ++h) {
                    const bool over = hovered &&
                                      std::abs(io.MousePos.x - handles[h].x) <= kHandleHitHalf &&
                                      std::abs(io.MousePos.y - handles[h].y) <= kHandleHitHalf;
                    if (over && hoveredHandle < 0) {
                        hoveredHandle = h + 1;
                    }
                    const bool active = (uiDragHandle == h + 1 && uiDragObjectId == object->id);
                    const ImVec2 hMin(handles[h].x - kHandleDrawHalf, handles[h].y - kHandleDrawHalf);
                    const ImVec2 hMax(handles[h].x + kHandleDrawHalf, handles[h].y + kHandleDrawHalf);
                    draw->AddRectFilled(hMin, hMax, (over || active) ? outlineCol : IM_COL32(245, 250, 255, 255));
                    draw->AddRect(hMin, hMax, IM_COL32(15, 24, 34, 255), 0.0f, 0, 1.2f);
                }

                if (uiDragHandle < 0 && hovered && !navigating && !io.KeyAlt && !IsObjectLockedByOther(object->id)) {
                    if (hoveredHandle > 0) {
                        uiManipulatorCaptured = true;
                        ImGui::SetMouseCursor(cursors[hoveredHandle - 1]);
                        if (ImGui::IsMouseClicked(0)) {
                            uiDragHandle = hoveredHandle;
                            uiDragObjectId = object->id;
                            uiDragStartMouse = io.MousePos;
                            uiDragStartPos = rt.anchoredPosition;
                            uiDragStartSize = rt.sizeDelta;
                            uiDragStartRect = r;
                            uiDragScale = entry->canvasScale;
                            uiDragBeforeJson = Scene::EncodeObjectJson(*object);
                        }
                    } else if (r.Contains(localMouseX, localMouseY) &&
                               uiSystem.PickTopmost(localMouseX, localMouseY) == object->id) {
                        uiManipulatorCaptured = true;
                        if (ImGui::IsMouseClicked(0)) {
                            uiDragHandle = 0;
                            uiDragObjectId = object->id;
                            uiDragStartMouse = io.MousePos;
                            uiDragStartPos = rt.anchoredPosition;
                            uiDragStartSize = rt.sizeDelta;
                            uiDragStartRect = r;
                            uiDragScale = entry->canvasScale;
                            uiDragBeforeJson = Scene::EncodeObjectJson(*object);
                        }
                    }
                }
            }
        }

        // Direct click-to-select (and immediate drag) on any visible UI element before 3D picking
        if (!uiManipulatorCaptured && uiDragHandle < 0 && hovered && !navigating && !io.KeyAlt &&
            ImGui::IsMouseClicked(0) && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
            const uint32_t uiPicked = uiSystem.PickTopmost(localMouseX, localMouseY);
            if (uiPicked != 0) {
                uiManipulatorCaptured = true;
                if (IsObjectLockedByOther(uiPicked)) {
                    const auto owner = CollabLockOwnerInfo(uiPicked);
                    Log("Collab: object is locked by " + (owner ? owner->name : std::string("another user")) + ".");
                } else {
                    if (io.KeyCtrl) {
                        ToggleSelection(uiPicked);
                    } else {
                        SelectSingle(uiPicked);
                    }
                    if (GameObject* pickedObj = scene.Find(uiPicked);
                        pickedObj && pickedObj->rectTransform && pickedObj->rectTransform->enabled) {
                        if (const std::optional<UILayoutEntry> entry = uiSystem.GetLayoutEntry(uiPicked)) {
                            uiDragHandle = 0;
                            uiDragObjectId = uiPicked;
                            uiDragStartMouse = io.MousePos;
                            uiDragStartPos = pickedObj->rectTransform->anchoredPosition;
                            uiDragStartSize = pickedObj->rectTransform->sizeDelta;
                            uiDragStartRect = entry->rect;
                            uiDragScale = entry->canvasScale;
                            uiDragBeforeJson = Scene::EncodeObjectJson(*pickedObj);
                        }
                    }
                }
            }
        }

        draw->PopClipRect();
    } else if (uiDragHandle >= 0) {
        uiDragHandle = -1;
        uiDragObjectId = 0;
        uiDragBeforeJson.clear();
    }

    // Marquee (box) multi-selection & single-click picking
    if (!playing && !io.KeyAlt && !navigating && !viewCubeHovered && !uiManipulatorCaptured &&
        !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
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
                    if (candidate.rectTransform.has_value() || candidate.uiCanvas.has_value()) continue;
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
        char speedBuf[ZealConstants::Buffers::ViewportPanel::SpeedBufCapacity];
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
    if (!object->collider && !object->player && !object->characterController)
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
        const ImU32 color = collider.isTrigger
            ? IM_COL32(95, 220, 255, 230)
            : (collider.type == ColliderType::Mesh || collider.type == ColliderType::ConvexHull
                   ? IM_COL32(255, 207, 99, 230)
                   : IM_COL32(99, 255, 151, 230));

        const glm::vec3 worldScale(
            std::max(0.001f, glm::length(glm::vec3(world[0]))),
            std::max(0.001f, glm::length(glm::vec3(world[1]))),
            std::max(0.001f, glm::length(glm::vec3(world[2]))));
        glm::mat3 rotMat(1.0f);
        rotMat[0] = glm::vec3(world[0]) / worldScale.x;
        rotMat[1] = glm::vec3(world[1]) / worldScale.y;
        rotMat[2] = glm::vec3(world[2]) / worldScale.z;
        const glm::vec3 centerWorld = glm::vec3(world * glm::vec4(collider.center, 1.0f));

        if (collider.type == ColliderType::Sphere) {
            const float radius = std::max(0.01f, collider.radius * std::max({worldScale.x, worldScale.y, worldScale.z}));
            auto drawRing = [&](glm::vec3 u, glm::vec3 v) {
                for (int i = 0; i < 32; ++i) {
                    const float a = i * 6.2831853f / 32.0f;
                    const float b = (i + 1) * 6.2831853f / 32.0f;
                    line(centerWorld + (u * std::cos(a) + v * std::sin(a)) * radius,
                         centerWorld + (u * std::cos(b) + v * std::sin(b)) * radius, color);
                }
            };
            drawRing(rotMat[0], rotMat[1]);
            drawRing(rotMat[0], rotMat[2]);
            drawRing(rotMat[1], rotMat[2]);
            draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 36}, color, "Sphere Collider");
        } else if (collider.type == ColliderType::Capsule) {
            const float horizScale = std::max(worldScale.x, worldScale.z);
            const float radius = std::max(0.01f, collider.radius * horizScale);
            const float totalH = std::max(radius * 2.0f + 0.02f, collider.height * worldScale.y);
            const float halfCyl = std::max(0.01f, (totalH - 2.0f * radius) * 0.5f);
            const glm::vec3 rx = rotMat[0], ry = rotMat[1], rz = rotMat[2];
            for (const float h : {-halfCyl, halfCyl}) {
                for (int i = 0; i < 32; ++i) {
                    const float a = i * 6.2831853f / 32.0f;
                    const float b = (i + 1) * 6.2831853f / 32.0f;
                    line(centerWorld + ry * h + (rx * std::cos(a) + rz * std::sin(a)) * radius,
                         centerWorld + ry * h + (rx * std::cos(b) + rz * std::sin(b)) * radius, color);
                }
            }
            for (const glm::vec3& dir : {rx, -rx, rz, -rz}) {
                line(centerWorld + dir * radius - ry * halfCyl, centerWorld + dir * radius + ry * halfCyl, color);
            }
            for (const glm::vec3& axis : {rx, rz}) {
                for (int upper = 0; upper < 2; ++upper) {
                    const float sign = upper ? 1.0f : -1.0f;
                    for (int i = 0; i < 16; ++i) {
                        const float a = i * 3.14159265f / 16.0f;
                        const float b = (i + 1) * 3.14159265f / 16.0f;
                        line(centerWorld + axis * (radius * std::cos(a)) + ry * (sign * (halfCyl + radius * std::sin(a))),
                             centerWorld + axis * (radius * std::cos(b)) + ry * (sign * (halfCyl + radius * std::sin(b))),
                             color);
                    }
                }
            }
            draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 36}, color, "Capsule Collider");
        } else {
            glm::vec3 minimum(-.5f), maximum(.5f);
            if ((collider.useMeshBounds || collider.type == ColliderType::Mesh || collider.type == ColliderType::ConvexHull) &&
                !object->mesh.empty()) {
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
            for (int i = 0; i < 8; ++i)
                for (int bit = 1; bit <= 4; bit *= 2)
                    if (!(i & bit))
                        line(points[i], points[i | bit], color);
            const char* label = collider.type == ColliderType::Box
                ? "Box Collider"
                : (collider.type == ColliderType::ConvexHull ? "Convex Hull Collider: bounds" : "Mesh Collider: bounds");
            draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 36}, color, label);
        }
    }
    if (object->characterController && object->characterController->enabled) {
        const auto& cc = *object->characterController;
        const glm::vec3 feet = glm::vec3(world * glm::vec4(cc.center, 1.0f));
        const float r = std::max(0.05f, cc.radius);
        const float h = std::max(r * 2.0f + 0.02f, cc.height);
        const ImU32 color = IM_COL32(72, 235, 190, 235);
        for (const float ringY : {r, h - r})
            for (int i = 0; i < 32; ++i) {
                const float a = i * 6.2831853f / 32.0f, b = (i + 1) * 6.2831853f / 32.0f;
                line(feet + glm::vec3(r * std::cos(a), ringY, r * std::sin(a)),
                     feet + glm::vec3(r * std::cos(b), ringY, r * std::sin(b)), color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int side : {-1, 1}) {
                glm::vec3 offset(0.0f);
                offset[axis == 0 ? 0 : 2] = side * r;
                line(feet + offset + glm::vec3(0.0f, r, 0.0f), feet + offset + glm::vec3(0.0f, h - r, 0.0f), color);
            }
        for (int axis = 0; axis < 2; ++axis)
            for (int upper = 0; upper < 2; ++upper)
                for (int i = 0; i < 16; ++i) {
                    const float a = i * 3.14159265f / 16.0f, b = (i + 1) * 3.14159265f / 16.0f;
                    auto point = [&](float angle) {
                        glm::vec3 v(0.0f);
                        v[axis == 0 ? 0 : 2] = r * std::cos(angle);
                        v.y = (upper ? h - r : r) + (upper ? 1.0f : -1.0f) * r * std::sin(angle);
                        return feet + v;
                    };
                    line(point(a), point(b), color);
                }
        draw->AddText({sceneOrigin.x + 12, sceneOrigin.y + 56}, color, "Character Controller (JPH::CharacterVirtual)");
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
