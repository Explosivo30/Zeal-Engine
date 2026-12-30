#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "AnimationStudio.h"
#include "../ComponentInspectorDrawer.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/ZealTime.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace ZealEditorUtil;

void Editor::LightInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<LightComponent>(
        activeScene, object, &GameObject::light, "Light", TR("Light", "Luz"), RebelUI::Icon::Light, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [&activeScene](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "type" && obj.light && obj.light->type != LightType::Directional &&
                (obj.id == activeScene.dayNight.sun || obj.id == activeScene.dayNight.moon)) {
                activeScene.dayNight.enabled = false;
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::CameraInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<CameraComponent>(
        activeScene, object, &GameObject::camera, "Camera", TR("Camera", "Cámara"), RebelUI::Icon::Camera, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [this, &activeScene](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "main" && obj.camera && obj.camera->main) {
                for (GameObject& other : activeScene.objects) {
                    if (other.id != obj.id && other.camera && (playing || !IsObjectLockedByOther(other.id))) {
                        other.camera->main = false;
                        if (!playing) SendObjectToCollab(other.id);
                    }
                }
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::ColliderInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<ColliderComponent>(
        activeScene, object, &GameObject::collider, "Collider", TR("Collider", "Colisionador"), RebelUI::Icon::Collider,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject& obj) {
            if (!obj.collider) return;
            if (obj.collider->type == ColliderType::Mesh) {
                ImGui::TextDisabled("%s", TR("Uses mesh triangles for static ramps and uneven surfaces.",
                                             "Usa triángulos de malla para rampas y superficies estáticas."));
            } else if (obj.collider->type == ColliderType::ConvexHull) {
                ImGui::TextDisabled("%s", TR("Generates a convex hull from the object mesh (supports Dynamic).",
                                             "Genera una envolvente convexa desde la malla (soporta Dynamic)."));
            }
        },
        [](GameObject&) {});
}

void Editor::RigidBodyInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<RigidBodyComponent>(
        activeScene, object, &GameObject::rigidBody, "RigidBody", TR("RigidBody", "RigidBody"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::JointInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<JointComponent>(
        activeScene, object, &GameObject::joint, "PhysicsJoint", TR("Physics Joint", "Articulación Física"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::DestructibleInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<DestructibleComponent>(
        activeScene, object, &GameObject::destructible, "Destructible",
        TR("Destructible (Voronoi)", "Destructible (Voronoi)"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.destructible) return;
            DestructibleComponent& ds = *obj.destructible;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Anchor Faces", "Caras Ancladas"));
            const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
            auto anchorBtn = [&](const char* label, std::uint32_t flag) {
                bool on = (ds.anchor & flag) != 0u;
                if (ImGui::Checkbox(label, &on)) {
                    if (on) ds.anchor |= flag;
                    else ds.anchor &= ~flag;
                    if (!playing) {
                        const std::string afterJson = Scene::EncodeObjectJson(obj);
                        if (afterJson != beforeJson) {
                            std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                            deltas.push_back({ obj.id, beforeJson, afterJson });
                            PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit Destructible Anchor", std::move(deltas)));
                            SendObjectToCollab(obj.id);
                        }
                    }
                }
            };
            anchorBtn("Bottom##Anc", AnchorBottom); ImGui::SameLine();
            anchorBtn("Top##Anc", AnchorTop);       ImGui::SameLine();
            anchorBtn("Left##Anc", AnchorLeft);
            anchorBtn("Right##Anc", AnchorRight);   ImGui::SameLine();
            anchorBtn("Front##Anc", AnchorFront);   ImGui::SameLine();
            anchorBtn("Back##Anc", AnchorBack);

            ImGui::Spacing();
            ImGui::BeginDisabled(playing);
            if (RebelUI::Button(TR("Bake Fracture (.zealfracture)", "Hornear Fractura (.zealfracture)"),
                                { -1.0f, 26.0f }, RebelUI::Kind::Secondary)) {
                VoronoiFractureSettings s;
                s.chunks = ds.chunks;
                s.seed = ds.seed;
                s.anchor = ds.anchor;
                s.density = ds.density;
                s.internalStrength = ds.internalStrength;
                s.colliderShrink = ds.colliderShrink;

                FractureAsset baked;
                if (obj.mesh.empty() || obj.mesh == "builtin:cube") {
                    baked = VoronoiFracturer::FractureBox(glm::vec3(-0.5f), glm::vec3(0.5f), s);
                } else if (const MeshAsset* mesh = assets.GetMeshAsset(obj.mesh)) {
                    baked = VoronoiFracturer::FractureMesh(*mesh, s);
                }
                if (baked.chunks.empty()) {
                    Log(obj.name + TR(": Blast bake failed. Check that the mesh is closed and consistently wound.",
                                      ": Blast no pudo generar la fractura. Comprueba que la malla esté cerrada y las caras bien orientadas."));
                    ImGui::EndDisabled();
                    return;
                }
                const std::string relPath = "Assets/Fractures/" + obj.name + "_" + std::to_string(obj.id) + ".zealfracture";
                const std::filesystem::path outPath = assets.Root() / std::filesystem::u8path(relPath);
                std::filesystem::create_directories(outPath.parent_path());
                baked.Save(outPath);
                ds.bakedAsset = relPath;
                if (!playing) {
                    const std::string afterJson = Scene::EncodeObjectJson(obj);
                    if (afterJson != beforeJson) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({ obj.id, beforeJson, afterJson });
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Bake Voronoi Fracture", std::move(deltas)));
                        SendObjectToCollab(obj.id);
                    }
                }
                Log("Baked Voronoi fracture (" + std::to_string(baked.chunks.size()) + " chunks, " +
                    std::to_string(baked.supportEdges.size()) + " edges) -> " + relPath);
            }
            ImGui::EndDisabled();
        },
        [](GameObject&) {});
}

void Editor::ClothInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<ClothComponent>(
        activeScene, object, &GameObject::cloth, "Cloth",
        TR("Cloth (Multithreaded)", "Tela (Multihilo)"), RebelUI::Icon::Mesh,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.cloth) return;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Fabric Presets", "Presets de Tejido"));
            const float btnW = (ImGui::GetContentRegionAvail().x - 18.0f) * 0.25f;
            auto applyPreset = [&](const char* name, float maxStretch, float stiffness, float sDamp, float damp) {
                const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                obj.cloth->maxStretchPercent = maxStretch;
                obj.cloth->stiffnessFactor = stiffness;
                obj.cloth->stretchDamping = sDamp;
                obj.cloth->damping = damp;
                if (!playing) {
                    const std::string afterJson = Scene::EncodeObjectJson(obj);
                    if (afterJson != beforeJson) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({ obj.id, beforeJson, afterJson });
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(std::string("Cloth Preset: ") + name, std::move(deltas)));
                        SendObjectToCollab(obj.id);
                    }
                }
            };
            if (RebelUI::Button(TR("Cotton", "Algodón"), { btnW, 22.0f }, RebelUI::Kind::Secondary))
                applyPreset("Cotton", 12.0f, 0.85f, 0.40f, 0.98f);
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Silk", "Seda"), { btnW, 22.0f }, RebelUI::Kind::Secondary))
                applyPreset("Silk", 18.0f, 0.65f, 0.15f, 0.99f);
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Canvas", "Lona"), { btnW, 22.0f }, RebelUI::Kind::Secondary))
                applyPreset("Canvas", 6.0f, 0.95f, 0.55f, 0.96f);
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Elastic", "Elástico"), { btnW, 22.0f }, RebelUI::Kind::Secondary))
                applyPreset("Elastic", 65.0f, 0.35f, 0.12f, 0.985f);
        },
        [](GameObject&) {});
}

void Editor::CameraBrainInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<CameraBrainComponent>(
        activeScene, object, &GameObject::cameraBrain, "CameraBrain",
        TR("Camera Brain", "Cerebro de Cámara"), RebelUI::Icon::Camera,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.cameraBrain) return;
            CameraBrainComponent& br = *obj.cameraBrain;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Custom Blend Overrides (From -> To)", "Blends Personalizados (De -> A)"));
            const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
            bool modified = false;
            static const char* kStyles[] = { "Cut", "EaseInOut", "EaseIn", "EaseOut", "Linear", "HardIn", "HardOut" };
            int removeIdx = -1;
            for (int i = 0; i < static_cast<int>(br.customBlends.size()); ++i) {
                ImGui::PushID(i);
                CameraBlendOverride& ov = br.customBlends[static_cast<std::size_t>(i)];
                char fromBuf[64]{};
                char toBuf[64]{};
                std::snprintf(fromBuf, sizeof(fromBuf), "%s", ov.fromName.c_str());
                std::snprintf(toBuf, sizeof(toBuf), "%s", ov.toName.c_str());
                ImGui::SetNextItemWidth(90.0f);
                if (ImGui::InputText("##From", fromBuf, sizeof(fromBuf))) { ov.fromName = fromBuf; modified = true; }
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::TextUnformatted("->");
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(90.0f);
                if (ImGui::InputText("##To", toBuf, sizeof(toBuf))) { ov.toName = toBuf; modified = true; }
                ImGui::SameLine(0.0f, 4.0f);
                int st = static_cast<int>(ov.blend.style);
                ImGui::SetNextItemWidth(80.0f);
                if (ImGui::Combo("##Style", &st, kStyles, 7)) {
                    ov.blend.style = static_cast<CameraBlendStyle>(std::clamp(st, 0, 6));
                    modified = true;
                }
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(52.0f);
                if (ImGui::DragFloat("##Dur", &ov.blend.duration, 0.05f, 0.0f, 15.0f, "%.2fs")) { modified = true; }
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::SmallButton("X")) removeIdx = i;
                ImGui::PopID();
            }
            if (removeIdx >= 0) {
                br.customBlends.erase(br.customBlends.begin() + removeIdx);
                modified = true;
            }
            if (RebelUI::Button(TR("+ Add Blend Override", "+ Añadir Blend"), { 0.0f, 22.0f }, RebelUI::Kind::Secondary)) {
                br.customBlends.push_back({ "*", "", { CameraBlendStyle::EaseInOut, 0.6f } });
                modified = true;
            }
            if (modified && !playing) {
                std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                deltas.push_back({ obj.id, beforeJson, Scene::EncodeObjectJson(obj) });
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit CameraBrain Blends", std::move(deltas)));
                SendObjectToCollab(obj.id);
            }
        },
        [](GameObject&) {});
}

void Editor::VirtualCameraInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<VirtualCameraComponent>(
        activeScene, object, &GameObject::virtualCamera, "VirtualCamera",
        TR("Virtual Camera", "Cámara Virtual"), RebelUI::Icon::Camera,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.virtualCamera) return;
            ImGui::Spacing();
            const bool isSolo = (soloVirtualCameraId == obj.id);
            if (!playing) {
                if (RebelUI::Button(isSolo ? TR("Exit Solo Preview", "Salir de Vista Previa")
                                           : TR("Solo Preview in Viewport", "Previsualizar en Viewport (Solo)"),
                                    { -1.0f, 24.0f }, isSolo ? RebelUI::Kind::Primary : RebelUI::Kind::Toggle, isSolo)) {
                    soloVirtualCameraId = isSolo ? 0 : obj.id;
                }
            }
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Camera Rig Presets", "Presets de Cámara"));
            const float btnW = (ImGui::GetContentRegionAvail().x - 18.0f) * 0.25f;
            auto applyRigPreset = [&](const char* label, auto configureFn) {
                const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                configureFn(*obj.virtualCamera);
                if (!playing) {
                    const std::string afterJson = Scene::EncodeObjectJson(obj);
                    if (afterJson != beforeJson) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({ obj.id, beforeJson, afterJson });
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(std::string("VCam Preset: ") + label, std::move(deltas)));
                        SendObjectToCollab(obj.id);
                    }
                }
            };
            if (RebelUI::Button("TPS Orbital", { btnW, 22.0f }, RebelUI::Kind::Secondary)) {
                applyRigPreset("TPS Orbital", [](VirtualCameraComponent& vc) {
                    vc.bodyMode = CameraBodyMode::Orbital;
                    vc.aimMode = CameraAimMode::Composer;
                    vc.orbitalRadius = 4.5f;
                    vc.orbitalPitch = 16.0f;
                    vc.followDamping = { 0.12f, 0.18f, 0.12f };
                    vc.trackedObjectOffset = { 0.0f, 1.4f, 0.0f };
                    vc.avoidObstacles = true;
                    vc.dynamicFovEnabled = true;
                    vc.dynamicFovMaxAdd = 12.0f;
                });
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button("Parkour FPS", { btnW, 22.0f }, RebelUI::Kind::Secondary)) {
                applyRigPreset("Parkour FPS", [](VirtualCameraComponent& vc) {
                    vc.bodyMode = CameraBodyMode::HardLock;
                    vc.bindingMode = CameraBindingMode::WorldSpace;
                    vc.followOffset = { 0.0f, 1.6f, 0.0f };
                    vc.aimMode = CameraAimMode::POV;
                    vc.fov = 78.0f;
                    vc.dynamicFovEnabled = true;
                    vc.dynamicFovMaxAdd = 22.0f;
                    vc.dynamicFovReferenceSpeed = 18.0f;
                    vc.avoidObstacles = false;
                    vc.noisePreset = CameraNoisePreset::SprintBob;
                    vc.noiseAmplitude = 0.25f;
                });
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button("Lock-On", { btnW, 22.0f }, RebelUI::Kind::Secondary)) {
                applyRigPreset("Lock-On", [](VirtualCameraComponent& vc) {
                    vc.bodyMode = CameraBodyMode::Transposer;
                    vc.aimMode = CameraAimMode::LockOn;
                    vc.lockOnShoulderOffset = { 0.9f, 1.85f, -4.4f };
                    vc.lockOnBlendWeight = 0.55f;
                    vc.lockOnDamping = 0.12f;
                    vc.avoidObstacles = true;
                });
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button("Dolly Cut", { btnW, 22.0f }, RebelUI::Kind::Secondary)) {
                applyRigPreset("Dolly Cut", [](VirtualCameraComponent& vc) {
                    vc.bodyMode = CameraBodyMode::TrackedDolly;
                    vc.aimMode = CameraAimMode::Composer;
                    vc.usePhysicalLens = true;
                    vc.focalLengthMm = 50.0f;
                    vc.followDamping = { 0.35f, 0.35f, 0.35f };
                    vc.avoidObstacles = false;
                    vc.noisePreset = CameraNoisePreset::HandheldMild;
                    vc.noiseAmplitude = 0.45f;
                });
            }
        },
        [this](GameObject& obj) {
            if (soloVirtualCameraId == obj.id) soloVirtualCameraId = 0;
        });
}

void Editor::CameraTargetGroupInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<CameraTargetGroupComponent>(
        activeScene, object, &GameObject::cameraTargetGroup, "CameraTargetGroup",
        TR("Camera Target Group", "Grupo de Objetivos de Cámara"), RebelUI::Icon::Camera,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this, &activeScene](GameObject& obj) {
            if (!obj.cameraTargetGroup) return;
            CameraTargetGroupComponent& tg = *obj.cameraTargetGroup;
            const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
            bool modified = false;
            int removeIdx = -1;
            for (int i = 0; i < static_cast<int>(tg.members.size()); ++i) {
                ImGui::PushID(i);
                CameraTargetGroupMember& m = tg.members[static_cast<std::size_t>(i)];
                const GameObject* targetObj = activeScene.Find(m.targetId);
                const std::string preview = targetObj ? targetObj->name : std::string(TR("<None>", "<Ninguno>"));
                ImGui::SetNextItemWidth(115.0f);
                if (ImGui::BeginCombo("##Tgt", preview.c_str())) {
                    if (ImGui::Selectable(TR("<None>", "<Ninguno>"), m.targetId == 0)) { m.targetId = 0; modified = true; }
                    for (const GameObject& cand : activeScene.objects) {
                        if (cand.id == obj.id) continue;
                        if (ImGui::Selectable((cand.name + "##" + std::to_string(cand.id)).c_str(), m.targetId == cand.id)) {
                            m.targetId = cand.id;
                            modified = true;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(58.0f);
                if (ImGui::DragFloat("##W", &m.weight, 0.05f, 0.0f, 20.0f, "W:%.2f")) modified = true;
                ImGui::SameLine(0.0f, 4.0f);
                ImGui::SetNextItemWidth(58.0f);
                if (ImGui::DragFloat("##R", &m.radius, 0.05f, 0.0f, 50.0f, "R:%.2f")) modified = true;
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::SmallButton("X")) removeIdx = i;
                ImGui::PopID();
            }
            if (removeIdx >= 0) {
                tg.members.erase(tg.members.begin() + removeIdx);
                modified = true;
            }
            if (RebelUI::Button(TR("+ Add Target", "+ Añadir Objetivo"), { 0.0f, 22.0f }, RebelUI::Kind::Secondary)) {
                tg.members.push_back({ 0u, 1.0f, 0.5f });
                modified = true;
            }
            if (modified && !playing) {
                std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                deltas.push_back({ obj.id, beforeJson, Scene::EncodeObjectJson(obj) });
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit CameraTargetGroup", std::move(deltas)));
                SendObjectToCollab(obj.id);
            }
        },
        [](GameObject&) {});
}

void Editor::CameraDollyTrackInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<CameraDollyTrackComponent>(
        activeScene, object, &GameObject::cameraDollyTrack, "CameraDollyTrack",
        TR("Camera Dolly Track", "Raíl de Cámara (Dolly)"), RebelUI::Icon::Camera,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.cameraDollyTrack) return;
            CameraDollyTrackComponent& dt = *obj.cameraDollyTrack;
            const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
            bool modified = false;
            ImGui::Spacing();
            ImGui::TextDisabled("%s (%d)", TR("Waypoints (Local)", "Puntos del Raíl (Local)"),
                                static_cast<int>(dt.waypoints.size()));
            int removeIdx = -1;
            for (int i = 0; i < static_cast<int>(dt.waypoints.size()); ++i) {
                ImGui::PushID(i);
                char lbl[24];
                std::snprintf(lbl, sizeof(lbl), "#%d", i);
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 28.0f);
                if (ImGui::DragFloat3(lbl, &dt.waypoints[static_cast<std::size_t>(i)].x, 0.1f)) modified = true;
                ImGui::SameLine(0.0f, 4.0f);
                if (dt.waypoints.size() > 2u && ImGui::SmallButton("X")) removeIdx = i;
                ImGui::PopID();
            }
            if (removeIdx >= 0) {
                dt.waypoints.erase(dt.waypoints.begin() + removeIdx);
                modified = true;
            }
            if (RebelUI::Button(TR("+ Add Waypoint", "+ Añadir Punto"), { 0.0f, 22.0f }, RebelUI::Kind::Secondary)) {
                const glm::vec3 nextPt = dt.waypoints.empty()
                    ? glm::vec3(0.0f)
                    : (dt.waypoints.back() + glm::vec3(2.0f, 0.0f, 0.0f));
                dt.waypoints.push_back(nextPt);
                modified = true;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Reverse", "Invertir"), { 0.0f, 22.0f }, RebelUI::Kind::Secondary)) {
                std::reverse(dt.waypoints.begin(), dt.waypoints.end());
                modified = true;
            }
            if (modified && !playing) {
                std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                deltas.push_back({ obj.id, beforeJson, Scene::EncodeObjectJson(obj) });
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit CameraDollyTrack", std::move(deltas)));
                SendObjectToCollab(obj.id);
            }
        },
        [](GameObject&) {});
}

void Editor::DecalInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<DecalComponent>(
        activeScene, object, &GameObject::decal, "Decal", TR("Decal (Projected)", "Decal (Proyectado)"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::ParticleSystemInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<ParticleSystemComponent>(
        activeScene, object, &GameObject::particleSystem, "ParticleSystem", TR("Particle System", "Sistema de Partículas"),
        RebelUI::Icon::Light, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "reset") {
                particleRuntimes[obj.id].Reset();
            }
        },
        [this, &activeScene](GameObject& obj) {
            if (!obj.particleSystem) return;
            const ParticleSystemComponent& ps = *obj.particleSystem;
            ImGui::TextDisabled("%s: %zu / %d", TR("Active", "Activas"), particleRuntimes[obj.id].ActiveCount(),
                                ps.maxParticles);
            ImGui::Spacing();
            const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
            if (RebelUI::Button(TR("Burst +25", "Ráfaga +25"), {halfW, 24.0f}, RebelUI::Kind::Secondary)) {
                particleRuntimes[obj.id].EmitBurst(ps, activeScene.WorldMatrix(obj.id), 25);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Reset Sim", "Reiniciar"), {halfW, 24.0f}, RebelUI::Kind::Utility)) {
                particleRuntimes[obj.id].Reset();
            }
        },
        [this](GameObject& obj) { particleRuntimes.erase(obj.id); });
}

void Editor::AudioListenerInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<AudioListenerComponent>(
        activeScene, object, &GameObject::audioListener, "AudioListener", TR("Audio Listener", "Oyente de Audio"),
        RebelUI::Icon::Play, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {
            ImGui::TextDisabled("%s", TR("Defines the 3D ear position and orientation in the scene.",
                                         "Define la posición y orientación del oído 3D en la escena."));
        },
        [](GameObject&) {});
}

void Editor::AudioSourceInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<AudioSourceComponent>(
        activeScene, object, &GameObject::audioSource, "AudioSource", TR("Audio Source", "Fuente de Audio"),
        RebelUI::Icon::Play, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this, &activeScene](GameObject& obj) {
            if (!obj.audioSource) return;
            const AudioSourceComponent& src = *obj.audioSource;
            const bool isPlaying = audioEngine.IsPlaying(obj.id);
            if (!src.clip.empty()) {
                try {
                    const float duration = AudioEngine::ProbeDurationSeconds(assets.Path(src.clip));
                    if (duration > 0.0f) {
                        const float cursor = isPlaying ? audioEngine.GetPlaybackSeconds(obj.id) : 0.0f;
                        ImGui::TextDisabled("%s: %.2fs / %.2fs", TR("Playback", "Tiempo"), cursor, duration);
                    }
                } catch (...) {
                }
            }
            ImGui::Spacing();
            const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
            ImGui::BeginDisabled(src.clip.empty());
            if (RebelUI::Button(isPlaying ? TR("Restart", "Reiniciar") : TR("Preview Play", "Reproducir"),
                                {halfW, 24.0f}, RebelUI::Kind::Secondary)) {
                audioEngine.Play(obj.id, activeScene, assets);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Stop", "Detener"), {halfW, 24.0f}, RebelUI::Kind::Utility)) {
                audioEngine.Stop(obj.id);
            }
            ImGui::EndDisabled();
        },
        [this](GameObject& obj) { audioEngine.Stop(obj.id); });
}

void Editor::CharacterControllerInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<CharacterControllerComponent>(
        activeScene, object, &GameObject::characterController, "CharacterController",
        TR("Character Controller (Jolt)", "Controlador de Personaje (Jolt)"), RebelUI::Icon::Player,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {
            ImGui::TextDisabled("%s", TR("Backed by JPH::CharacterVirtual. Control from scripts via CharacterController::MoveAndSlide().",
                                         "Basado en JPH::CharacterVirtual. Contrólalo desde scripts con CharacterController::MoveAndSlide()."));
        },
        [](GameObject&) {});
}

void Editor::PlayerInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<PlayerComponent>(
        activeScene, object, &GameObject::player, "Player", TR("Player FPS", "Jugador FPS"), RebelUI::Icon::Player,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {
            ImGui::TextDisabled("%s", TR("Object origin marks feet. Camera sits at eye height.",
                                         "El origen marca los pies. La cámara se coloca a la altura de los ojos."));
        },
        [](GameObject&) {});
}

void Editor::SkinnedMeshInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<SkinnedMeshRendererComponent>(
        activeScene, object, &GameObject::skinnedMesh, "SkinnedMesh", TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"),
        RebelUI::Icon::Cube, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "modelAsset" && obj.skinnedMesh && obj.skinnedMesh->texture.empty() &&
                !obj.skinnedMesh->modelAsset.empty()) {
                obj.skinnedMesh->texture = assets.MatchingTexture(obj.skinnedMesh->modelAsset);
            }
        },
        [this](GameObject& obj) {
            if (obj.skinnedMesh && !obj.skinnedMesh->modelAsset.empty()) {
                if (const SkinnedModelAsset* asset = assets.GetSkinnedAsset(obj.skinnedMesh->modelAsset)) {
                    if (!playing && ImGui::Button(TR("Open Animation Studio", "Abrir estudio de animación")))
                        OpenAnimation(obj.id, obj.animator ? obj.animator->animationAsset : "");
                    ImGui::TextDisabled("%s: %zu %s, %zu %s, %zu %s, %zu %s",
                                        TR("Info", "Info"),
                                        asset->skeleton.bones.size(), TR("bones", "huesos"),
                                        asset->clips.size(), TR("clips", "clips"),
                                        asset->submeshes.size(), TR("submeshes", "submallas"),
                                        asset->materialNames.size(), TR("materials", "materiales"));
                }
            }
        },
        [](GameObject&) {});
}

void Editor::LightProbeGroupInspector(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    DrawReflectedComponent<LightProbeGroupComponent>(
        activeScene, object, &GameObject::lightProbeGroup, "LightProbeGroup",
        TR("Light Probe Group (SH L2)", "Grupo Light Probes (SH L2)"), RebelUI::Icon::Light, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return !playing && IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { if (!playing) SendObjectToCollab(id); },
        [this]() { if (!playing) history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this, &activeScene](GameObject& obj) {
            if (!obj.lightProbeGroup) return;
            LightProbeGroupComponent& lp = *obj.lightProbeGroup;
            ImGui::TextDisabled("%s: %s", TR("Status", "Estado"),
                                lp.baked ? TR("Baked (SH L2)", "Horneado (SH L2)") : TR("Not baked", "Sin hornear"));
            ImGui::Spacing();
            if (RebelUI::Button(TR("Bake Light Probes", "Hornear Light Probes"),
                                {ImGui::GetContentRegionAvail().x, 26.0f}, RebelUI::Kind::Primary)) {
                const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                const glm::vec3 zenith = glm::max(activeScene.lighting.background * 1.4f + glm::vec3(0.06f, 0.12f, 0.24f),
                                                  glm::vec3(0.04f, 0.08f, 0.18f));
                const glm::vec3 horizon = glm::max(activeScene.lighting.background * 1.8f + glm::vec3(0.22f, 0.26f, 0.34f),
                                                   glm::vec3(0.18f, 0.22f, 0.28f));
                const glm::vec3 ground(0.07f, 0.06f, 0.055f);
                glm::vec3 sunDir = glm::normalize(glm::vec3(0.5f, 0.85f, 0.35f));
                glm::vec3 sunCol(1.0f, 0.96f, 0.90f);
                for (const GameObject& other : activeScene.objects) {
                    if (other.light && other.light->enabled && other.light->type == LightType::Directional) {
                        const glm::mat4 w = activeScene.WorldMatrix(other.id);
                        sunDir = -glm::normalize(glm::mat3(w) * glm::vec3(0.0f, 0.0f, -1.0f));
                        sunCol = other.light->color;
                        break;
                    }
                }
                lp.bakedIrradiance = SphericalHarmonicsL2::BakeSkyAndSun(zenith, horizon, ground, sunDir, sunCol);
                lp.baked = true;
                if (!playing) {
                    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                    deltas.push_back({obj.id, beforeJson, Scene::EncodeObjectJson(obj)});
                    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Bake Light Probes", std::move(deltas), 0ULL));
                    history.BreakMergeChain();
                    SendObjectToCollab(obj.id);
                }
                Log("Baked LightProbeGroup SH L2 irradiance.");
            }
        },
        [](GameObject&) {});
}

void Editor::AnimatorInspector(GameObject& object) {
    using namespace ZealUI;
    AnimatorComponent& anim = *object.animator;
    const std::string beforeJson = !playing ? Scene::EncodeObjectJson(object) : std::string();
    auto commitAnimator = [&](const std::string& actionName, uint64_t mergeKey = 0ULL) {
        if (playing) return;
        const std::string afterJson = Scene::EncodeObjectJson(object);
        if (afterJson == beforeJson) return;
        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
        deltas.push_back({object.id, beforeJson, afterJson});
        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(actionName, std::move(deltas), mergeKey));
        if (mergeKey == 0ULL) history.BreakMergeChain();
        SendObjectToCollab(object.id);
    };

    bool enabled = anim.enabled;
    const auto card = RebelUI::BeginComponentCard("Animator", TR("Animator", "Animador"), RebelUI::Icon::Play, &enabled,
                                                  true, true, true);
    if (card.toggledEnabled) {
        anim.enabled = enabled;
        commitAnimator("Toggle Animator");
    }
    if (card.resetClicked) {
        anim = AnimatorComponent{};
        commitAnimator("Reset Animator");
    }
    if (card.open) {
        const SkinnedModelAsset* asset = (object.skinnedMesh && !object.skinnedMesh->modelAsset.empty())
                                             ? assets.GetSkinnedAsset(object.skinnedMesh->modelAsset)
                                             : nullptr;
        const std::string path = anim.animationAsset.empty() ? TR("Imported clips", "Clips importados") :
            assets.ResolveKey(anim.animationAsset);
        if (ImGui::BeginCombo(TR("Animation", "Animación"), path.c_str())) {
            if (ImGui::Selectable(TR("Imported clips", "Clips importados"), anim.animationAsset.empty())) {
                anim.animationAsset.clear();
                anim.clipOverrides.clear();
                commitAnimator("Use imported clips");
            }
            for (const AssetEntry& entry : assets.Entries()) {
                if (entry.kind != AssetKind::Clip && entry.kind != AssetKind::AnimatorGraph) continue;
                if (ImGui::Selectable(entry.key.c_str(), path == entry.key)) {
                    anim.animationAsset = entry.guid.empty() ? entry.key : entry.guid;
                    anim.clipOverrides.clear();
                    anim.currentTime = 0;
                    commitAnimator("Assign animation");
                }
            }
            ImGui::EndCombo();
        }
        if (std::filesystem::path(path).extension() == ".zealgraph" &&
            ImGui::TreeNode(TR("Actor clip overrides", "Clips de este personaje"))) {
            try {
                const AnimationDocument graph = AnimationDocument::Load(assets.Path(path));
                for (const GraphLayer& layer : graph.layers) {
                    for (const GraphState& state : layer.states) {
                        const std::string id = layer.name + "/" + state.name;
                        const auto found = anim.clipOverrides.find(id);
                        const std::string label = found == anim.clipOverrides.end()
                            ? TR("Graph default", "Usar el grafo") : assets.ResolveKey(found->second);
                        if (!ImGui::BeginCombo(id.c_str(), label.c_str())) continue;
                        if (ImGui::Selectable(TR("Graph default", "Usar el grafo"))) {
                            anim.clipOverrides.erase(id);
                            commitAnimator("Restore graph clip");
                        }
                        for (const AssetEntry& entry : assets.Entries()) {
                            if (entry.kind != AssetKind::Clip) continue;
                            if (ImGui::Selectable(entry.key.c_str(), label == entry.key)) {
                                anim.clipOverrides[id] = entry.guid.empty() ? entry.key : entry.guid;
                                commitAnimator("Override state clip");
                            }
                        }
                        ImGui::EndCombo();
                    }
                }
            } catch (const std::exception& error) { ImGui::TextWrapped("%s", error.what()); }
            ImGui::TreePop();
        }
        float clipDuration = 0.0f;

        if (ImGui::BeginTable("##AnimatorProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            RebelUI::PropertyLabel(TR("Clip", "Clip"));
            ImGui::SetNextItemWidth(-1.0f);
            const std::string clipPreview =
                anim.clipName.empty() ? std::string(TR("(None)", "(Ninguno)")) : anim.clipName;
            if (ImGui::BeginCombo("##AnimClip", clipPreview.c_str())) {
                if (ImGui::Selectable(TR("(None)", "(Ninguno)"), anim.clipName.empty())) {
                    anim.clipName.clear();
                    commitAnimator("Select Animator Clip");
                }
                if (asset) {
                    for (const AnimationClipAsset& clip : asset->clips) {
                        const bool isSelected = (anim.clipName == clip.name);
                        if (ImGui::Selectable(clip.name.c_str(), isSelected)) {
                            anim.clipName = clip.name;
                            anim.currentTime = 0.0f;
                            commitAnimator("Select Animator Clip");
                        }
                        if (isSelected)
                            ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            if (asset && !anim.clipName.empty()) {
                const int idx = asset->FindClipIndex(anim.clipName.c_str());
                if (idx >= 0)
                    clipDuration = asset->clips[static_cast<std::size_t>(idx)].duration;
            }

            RebelUI::PropertyLabel(TR("Playing", "Reproducir"));
            bool isPlaying = anim.playing;
            if (RebelUI::ToggleSwitch("##AnimPlaying", &isPlaying)) {
                anim.playing = isPlaying;
                commitAnimator("Toggle Animator Playing");
            }

            RebelUI::PropertyLabel(TR("Loop", "Bucle"));
            bool isLoop = anim.loop;
            if (RebelUI::ToggleSwitch("##AnimLoop", &isLoop)) {
                anim.loop = isLoop;
                commitAnimator("Toggle Animator Loop");
            }

            RebelUI::PropertyLabel(TR("Speed", "Velocidad"));
            float speedVal = anim.speed;
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##AnimSpeed", &speedVal, ZealConstants::Editor::InspectorComponents::StepAnimSpeed, ZealConstants::Editor::InspectorComponents::MinAnimSpeed, ZealConstants::Editor::InspectorComponents::MaxAnimSpeed, "%.2f") && std::isfinite(speedVal)) {
                anim.speed = std::clamp(speedVal, -5.0f, 5.0f);
                commitAnimator("Edit Animator Speed", CommandHistory::MakeMergeKey(object.id, 601u));
            }

            RebelUI::PropertyLabel(TR("Time Channel", "Canal Tiempo"));
            const char* channels[] = {"World", "Player", "Enemies", "Effects", "UI"};
            int chIdx = std::clamp(static_cast<int>(anim.timeChannel), 0, 4);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##AnimTimeChannel", &chIdx, channels, 5)) {
                anim.timeChannel = static_cast<TimeChannelId>(chIdx);
                commitAnimator("Edit Animator Time Channel");
            }

            RebelUI::PropertyLabel(TR("Scrub Time", "Tiempo"));
            float scrub = anim.currentTime;
            const float maxScrub = std::max(clipDuration, 0.01f);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##AnimScrub", &scrub, ZealConstants::Editor::InspectorComponents::MinAnimScrub, maxScrub, "%.3f s") && std::isfinite(scrub)) {
                anim.currentTime = std::clamp(scrub, 0.0f, maxScrub);
                commitAnimator("Scrub Animator", CommandHistory::MakeMergeKey(object.id, 602u));
            }

            RebelUI::PropertyLabel(TR("CrossFade", "CrossFade"));
            float fadeVal = anim.defaultCrossFade;
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##AnimCrossFade", &fadeVal, ZealConstants::Editor::InspectorComponents::StepAnimCrossFade, ZealConstants::Editor::InspectorComponents::MinAnimCrossFade, ZealConstants::Editor::InspectorComponents::MaxAnimCrossFade, "%.2f s") && std::isfinite(fadeVal)) {
                anim.defaultCrossFade = std::clamp(fadeVal, 0.0f, 3.0f);
                commitAnimator("Edit Animator CrossFade", CommandHistory::MakeMergeKey(object.id, 603u));
            }

            ImGui::EndTable();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextDisabled("%s (%zu)", TR("Animation Events", "Eventos de Animación"), anim.events.size());
        ImGui::SameLine();
        if (ImGui::SmallButton(TR("+ Event##AnimEvAdd", "+ Evento##AnimEvAdd"))) {
            AnimatorClipEvent ev;
            ev.clipName = anim.clipName;
            ev.time = anim.currentTime;
            ev.name = "Event";
            anim.events.push_back(std::move(ev));
            commitAnimator("Add Animation Event");
        }

        int removeIdx = -1;
        for (std::size_t i = 0; i < anim.events.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            AnimatorClipEvent& ev = anim.events[i];
            char nameBuf[ZealConstants::Buffers::InspectorComponents::NameBufCapacity]{};
            Zeal::Platform::CopyString(nameBuf, ev.name);
            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::InputText("##EvName", nameBuf, sizeof(nameBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                ev.name = nameBuf;
                commitAnimator("Rename Animation Event");
            }
            ImGui::SameLine();
            float t = ev.time;
            ImGui::SetNextItemWidth(68.0f);
            if (ImGui::DragFloat("##EvTime", &t, ZealConstants::Editor::InspectorComponents::StepEvTime, ZealConstants::Editor::InspectorComponents::MinEvTime, std::max(clipDuration, 10.0f), "%.2fs") &&
                std::isfinite(t)) {
                ev.time = std::max(0.0f, t);
                commitAnimator("Edit Animation Event Time", CommandHistory::MakeMergeKey(object.id, 610u + static_cast<uint32_t>(i)));
            }
            ImGui::SameLine();
            char clipBuf[ZealConstants::Buffers::InspectorComponents::ClipBufCapacity]{};
            Zeal::Platform::CopyString(clipBuf, ev.clipName);
            ImGui::SetNextItemWidth(76.0f);
            if (ImGui::InputText("##EvClip", clipBuf, sizeof(clipBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                ev.clipName = clipBuf;
                commitAnimator("Edit Animation Event Clip");
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("X##EvDel")) {
                removeIdx = static_cast<int>(i);
            }
            ImGui::PopID();
        }
        if (removeIdx >= 0 && static_cast<std::size_t>(removeIdx) < anim.events.size()) {
            anim.events.erase(anim.events.begin() + removeIdx);
            commitAnimator("Remove Animation Event");
        }

        RebelUI::EndComponentCard();
    }
    if (card.removeClicked) {
        object.animator.reset();
        commitAnimator("Remove Animator");
    }
}

void Editor::UIInspectors(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;

    auto commitUiObj = [this](GameObject& obj, const std::string& beforeJson, const std::string& actionName) {
        if (playing) return;
        const std::string afterJson = Scene::EncodeObjectJson(obj);
        if (afterJson == beforeJson) return;
        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
        deltas.push_back({obj.id, beforeJson, afterJson});
        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(actionName, std::move(deltas), 0ULL));
        history.BreakMergeChain();
        SendObjectToCollab(obj.id);
    };

    auto drawUi = [&](auto memberPtr, const char* id, const char* title, RebelUI::Icon icon, auto footerFn) {
        using CompT = typename std::remove_reference_t<decltype(object.*memberPtr)>::value_type;
        DrawReflectedComponent<CompT>(
            activeScene, object, memberPtr, id, title, icon, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return !playing && IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { if (!playing) SendObjectToCollab(objId); },
            [this]() { if (!playing) history.BreakMergeChain(); },
            [](GameObject&, const std::string&) {},
            footerFn,
            [](GameObject&) {});
    };

    if (object.uiCanvas) {
        drawUi(&GameObject::uiCanvas, "UICanvas", TR("UI Canvas", "Canvas UI"), RebelUI::Icon::Grid, [](GameObject&) {});
    }

    if (object.rectTransform) {
        drawUi(&GameObject::rectTransform, "RectTransform", TR("Rect Transform", "Rect Transform"), RebelUI::Icon::Move,
               [this, &commitUiObj](GameObject& obj) {
                   if (!obj.rectTransform) return;
                   RectTransformComponent& rt = *obj.rectTransform;
                   const auto approx = [](float a, float b) { return std::fabs(a - b) < 0.01f; };

                   struct AnchorPreset {
                       const char* name;
                       glm::vec2 minA;
                       glm::vec2 maxA;
                       glm::vec2 pivot;
                   };
                   static const AnchorPreset kPresets[16] = {
                       // Row 0: Top
                       {"Top-Left",       {0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}},
                       {"Top-Center",     {0.5f, 0.0f}, {0.5f, 0.0f}, {0.5f, 0.0f}},
                       {"Top-Right",      {1.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 0.0f}},
                       {"Top-Stretch",    {0.0f, 0.0f}, {1.0f, 0.0f}, {0.5f, 0.0f}},
                       // Row 1: Middle
                       {"Middle-Left",    {0.0f, 0.5f}, {0.0f, 0.5f}, {0.0f, 0.5f}},
                       {"Center",         {0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}},
                       {"Middle-Right",   {1.0f, 0.5f}, {1.0f, 0.5f}, {1.0f, 0.5f}},
                       {"Middle-Stretch", {0.0f, 0.5f}, {1.0f, 0.5f}, {0.5f, 0.5f}},
                       // Row 2: Bottom
                       {"Bottom-Left",    {0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 1.0f}},
                       {"Bottom-Center",  {0.5f, 1.0f}, {0.5f, 1.0f}, {0.5f, 1.0f}},
                       {"Bottom-Right",   {1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 1.0f}},
                       {"Bottom-Stretch", {0.0f, 1.0f}, {1.0f, 1.0f}, {0.5f, 1.0f}},
                       // Row 3: Stretch
                       {"Stretch-Left",   {0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.5f}},
                       {"Stretch-Center", {0.5f, 0.0f}, {0.5f, 1.0f}, {0.5f, 0.5f}},
                       {"Stretch-Right",  {1.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.5f}},
                       {"Stretch All",    {0.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.5f}},
                   };

                   int currentPreset = -1;
                   for (int i = 0; i < 16; ++i) {
                       if (approx(rt.anchorMin.x, kPresets[i].minA.x) &&
                           approx(rt.anchorMin.y, kPresets[i].minA.y) &&
                           approx(rt.anchorMax.x, kPresets[i].maxA.x) &&
                           approx(rt.anchorMax.y, kPresets[i].maxA.y)) {
                           currentPreset = i;
                           break;
                       }
                   }

                   ImGui::Spacing();
                   const std::string btnText = std::string(TR("Anchor Preset: ", "Anclaje: ")) +
                       (currentPreset >= 0 ? kPresets[currentPreset].name : TR("Custom", "Personalizado"));
                   if (RebelUI::Button(btnText.c_str(), {ImGui::GetContentRegionAvail().x, 24.0f}, RebelUI::Kind::Secondary)) {
                       ImGui::OpenPopup("##AnchorPresetPopup");
                   }

                   if (ImGui::BeginPopup("##AnchorPresetPopup")) {
                       static bool alsoSetPivot = true;
                       ImGui::TextDisabled("%s", TR("Anchor Presets (4x4)", "Presets de Anclaje (4x4)"));
                       ImGui::Checkbox(TR("Also set Pivot", "Ajustar Pivot también"), &alsoSetPivot);
                       ImGui::Spacing();

                       const ThemePalette pal = BuildPalette();
                       const float cellSz = 32.0f;
                       ImDrawList* dl = ImGui::GetWindowDrawList();

                       for (int r = 0; r < 4; ++r) {
                           for (int c = 0; c < 4; ++c) {
                               const int idx = r * 4 + c;
                               const AnchorPreset& pr = kPresets[idx];
                               if (c > 0) ImGui::SameLine(0.0f, 4.0f);
                               ImGui::PushID(idx);
                               const ImVec2 pMin = ImGui::GetCursorScreenPos();
                               const ImVec2 pMax{pMin.x + cellSz, pMin.y + cellSz};
                               const bool selected = (idx == currentPreset);
                               if (ImGui::InvisibleButton("##AnchorCell", {cellSz, cellSz})) {
                                   const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                                   rt.anchorMin = pr.minA;
                                   rt.anchorMax = pr.maxA;
                                   if (alsoSetPivot) {
                                       rt.pivot = pr.pivot;
                                   }
                                   commitUiObj(obj, beforeJson, std::string("Anchor Preset: ") + pr.name);
                                   ImGui::CloseCurrentPopup();
                               }
                               const bool hovered = ImGui::IsItemHovered();
                               const ImU32 bgCol = ImGui::GetColorU32(selected ? pal.accentSoft : hovered ? pal.bgCardHeader : pal.bgCard);
                               const ImU32 borderCol = ImGui::GetColorU32(selected ? pal.accent : hovered ? pal.borderStrong : pal.borderSubtle);
                               dl->AddRectFilled(pMin, pMax, bgCol, 4.0f);
                               dl->AddRect(pMin, pMax, borderCol, 4.0f, 0, selected ? 1.5f : 1.0f);

                               // Draw mini parent frame + anchor indicator
                               const ImVec2 inMin{pMin.x + 6.0f, pMin.y + 6.0f};
                               const ImVec2 inMax{pMax.x - 6.0f, pMax.y - 6.0f};
                               const float inW = inMax.x - inMin.x;
                               const float inH = inMax.y - inMin.y;
                               dl->AddRect(inMin, inMax, IM_COL32(140, 148, 165, 110), 1.0f);

                               const float ax0 = inMin.x + pr.minA.x * inW;
                               const float ay0 = inMin.y + pr.minA.y * inH;
                               const float ax1 = inMin.x + pr.maxA.x * inW;
                               const float ay1 = inMin.y + pr.maxA.y * inH;
                               const ImU32 anchorCol = ImGui::GetColorU32(selected ? pal.accentHover : pal.accent);
                               const bool stretchX = !approx(pr.minA.x, pr.maxA.x);
                               const bool stretchY = !approx(pr.minA.y, pr.maxA.y);

                               if (stretchX && stretchY) {
                                   dl->AddRectFilled({ax0 + 2.0f, ay0 + 2.0f}, {ax1 - 2.0f, ay1 - 2.0f},
                                                     IM_COL32(235, 92, 92, 95), 1.0f);
                                   dl->AddRect({ax0 + 2.0f, ay0 + 2.0f}, {ax1 - 2.0f, ay1 - 2.0f}, anchorCol, 1.0f, 0, 1.5f);
                               } else if (stretchX) {
                                   dl->AddLine({ax0 + 1.0f, ay0}, {ax1 - 1.0f, ay0}, anchorCol, 2.5f);
                               } else if (stretchY) {
                                   dl->AddLine({ax0, ay0 + 1.0f}, {ax0, ay1 - 1.0f}, anchorCol, 2.5f);
                               } else {
                                   dl->AddCircleFilled({ax0, ay0}, 3.2f, anchorCol, 12);
                               }

                               if (hovered) {
                                   ImGui::SetTooltip("%s", pr.name);
                               }
                               ImGui::PopID();
                           }
                       }
                       ImGui::EndPopup();
                   }
               });
    }

    if (object.uiImage) {
        drawUi(&GameObject::uiImage, "UIImage", TR("UI Image", "Imagen UI"), RebelUI::Icon::Cube, [](GameObject&) {});
    }
    if (object.uiText) {
        drawUi(&GameObject::uiText, "UIText", TR("UI Text", "Texto UI"), RebelUI::Icon::Script, [](GameObject&) {});
    }

    if (object.uiButton) {
        drawUi(&GameObject::uiButton, "UIButton", TR("UI Button", "Botón UI"), RebelUI::Icon::Plus,
               [this, &commitUiObj](GameObject& obj) {
                   if (!obj.uiButton) return;
                   UIButtonComponent& btn = *obj.uiButton;
                   static const char* kActionPresets[] = {
                       "Custom",
                       "Resume Game (ui.resume)",
                       "Quick Save (ui.quicksave)",
                       "Load Scene (ui.load_scene:...)",
                       "Quit Game (ui.quit)"
                   };
                   const std::string loadPrefix = "ui.load_scene:";
                   int presetIdx = 0;
                   if (btn.actionId == "ui.resume") presetIdx = 1;
                   else if (btn.actionId == "ui.quicksave") presetIdx = 2;
                   else if (btn.actionId.rfind(loadPrefix, 0) == 0) presetIdx = 3;
                   else if (btn.actionId == "ui.quit") presetIdx = 4;

                   ImGui::Spacing();
                   ImGui::SetNextItemWidth(-1.0f);
                   if (ImGui::Combo(TR("Action Preset", "Acción"), &presetIdx, kActionPresets, 5)) {
                       const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                       if (presetIdx == 1) btn.actionId = "ui.resume";
                       else if (presetIdx == 2) btn.actionId = "ui.quicksave";
                       else if (presetIdx == 3) {
                           if (btn.actionId.rfind(loadPrefix, 0) != 0) {
                               std::string firstScene;
                               for (const AssetEntry& e : assets.Entries()) {
                                   if (e.kind == AssetKind::Scene) { firstScene = e.key; break; }
                               }
                               btn.actionId = loadPrefix + firstScene;
                           }
                       } else if (presetIdx == 4) btn.actionId = "ui.quit";
                       commitUiObj(obj, beforeJson, "Set UI Button Action");
                   }

                   if (presetIdx == 3) {
                       const std::string curScene = btn.actionId.size() > loadPrefix.size()
                           ? btn.actionId.substr(loadPrefix.size())
                           : std::string();
                       const std::string preview = curScene.empty() ? std::string(TR("(Select Scene)", "(Elegir escena)")) : curScene;
                       ImGui::SetNextItemWidth(-1.0f);
                       if (ImGui::BeginCombo(TR("Target Scene", "Escena destino"), preview.c_str())) {
                           for (const AssetEntry& e : assets.Entries()) {
                               if (e.kind != AssetKind::Scene) continue;
                               const bool isSel = (curScene == e.key);
                               if (ImGui::Selectable(e.key.c_str(), isSel)) {
                                   const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                                   btn.actionId = loadPrefix + e.key;
                                   commitUiObj(obj, beforeJson, "Set UI Button Load Scene");
                               }
                               if (isSel) ImGui::SetItemDefaultFocus();
                           }
                           ImGui::EndCombo();
                       }
                   }
               });
    }

    if (object.uiSlider) {
        drawUi(&GameObject::uiSlider, "UISlider", TR("UI Slider", "Slider UI"), RebelUI::Icon::Snap,
               [this, &commitUiObj](GameObject& obj) {
                   if (!obj.uiSlider) return;
                   UISliderComponent& sl = *obj.uiSlider;
                   static const char* kSliderKeys[] = {
                       "Custom",
                       "audio.master",
                       "audio.sfx",
                       "audio.music",
                       "audio.voice",
                       "video.fov",
                       "video.renderScale",
                       "controls.sensitivity"
                   };
                   int keyIdx = 0;
                   for (int i = 1; i < 8; ++i) {
                       if (sl.settingKey == kSliderKeys[i]) { keyIdx = i; break; }
                   }
                   ImGui::Spacing();
                   ImGui::SetNextItemWidth(-1.0f);
                   if (ImGui::Combo(TR("Setting Key", "Ajuste"), &keyIdx, kSliderKeys, 8)) {
                       if (keyIdx > 0) {
                           const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                           sl.settingKey = kSliderKeys[keyIdx];
                           commitUiObj(obj, beforeJson, "Set UI Slider Setting Key");
                       }
                   }
               });
    }

    if (object.uiToggle) {
        drawUi(&GameObject::uiToggle, "UIToggle", TR("UI Toggle", "Toggle UI"), RebelUI::Icon::Snap,
               [this, &commitUiObj](GameObject& obj) {
                   if (!obj.uiToggle) return;
                   UIToggleComponent& tg = *obj.uiToggle;
                   static const char* kToggleKeys[] = {
                       "Custom",
                       "video.vsync",
                       "video.fullscreen",
                       "controls.invertY"
                   };
                   int keyIdx = 0;
                   for (int i = 1; i < 4; ++i) {
                       if (tg.settingKey == kToggleKeys[i]) { keyIdx = i; break; }
                   }
                   ImGui::Spacing();
                   ImGui::SetNextItemWidth(-1.0f);
                   if (ImGui::Combo(TR("Setting Key", "Ajuste"), &keyIdx, kToggleKeys, 4)) {
                       if (keyIdx > 0) {
                           const std::string beforeJson = !playing ? Scene::EncodeObjectJson(obj) : std::string();
                           tg.settingKey = kToggleKeys[keyIdx];
                           commitUiObj(obj, beforeJson, "Set UI Toggle Setting Key");
                       }
                   }
               });
    }
}

void Editor::NavMeshInspectors(GameObject& object) {
    using namespace ZealUI;
    Scene& activeScene = playing ? playScene : scene;
    if (object.navMeshSurface) {
        DrawReflectedComponent<NavMeshSurfaceComponent>(
            activeScene, object, &GameObject::navMeshSurface, "NavMeshSurface",
            TR("NavMesh Surface", "Superficie NavMesh"), RebelUI::Icon::Grid, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return !playing && IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { if (!playing) SendObjectToCollab(objId); },
            [this]() { if (!playing) history.BreakMergeChain(); },
            [](GameObject&, const std::string&) {},
            [this](GameObject& obj) {
                if (!obj.navMeshSurface) return;
                const float availW = ImGui::GetContentRegionAvail().x;
                const float halfW = std::max(40.0f, (availW - 6.0f) * 0.5f);
                ImGui::BeginDisabled(playing);
                if (RebelUI::Button(TR("Bake NavMesh", "Hornear NavMesh"), {halfW, 26.0f}, RebelUI::Kind::Primary)) {
                    if (navMeshWorld.BakeFromScene(scene, &assets, *obj.navMeshSurface)) {
                        const std::string stem = scenePath.empty() ? std::string("Scene") : scenePath.stem().u8string();
                        const std::string relKey = "Assets/NavMesh/" + stem + ".zealnav";
                        if (navMeshWorld.SaveToFile(assets.Root() / relKey)) {
                            obj.navMeshSurface->bakedAsset = relKey;
                            dirty = true;
                            SendObjectToCollab(obj.id);
                        }
                        const NavMeshBakeStats st = navMeshWorld.Stats();
                        Log("NavMesh baked: " + std::to_string(st.polygonCount) + " polygons.");
                        Notify("NavMesh baked (" + std::to_string(st.polygonCount) + " polys)", ToastKind::Success, 2.5f);
                    } else {
                        Log("NavMesh bake failed: no walkable static geometry found.");
                        Notify("NavMesh bake failed", ToastKind::Error, 3.0f);
                    }
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Clear", "Limpiar"), {halfW, 26.0f}, RebelUI::Kind::Utility)) {
                    navMeshWorld.Clear();
                    Notify("NavMesh cleared", ToastKind::Info, 2.0f);
                }
                ImGui::EndDisabled();
                if (navMeshWorld.HasNavMesh()) {
                    const NavMeshBakeStats st = navMeshWorld.Stats();
                    ImGui::TextDisabled("%d %s, %d %s", st.polygonCount, TR("polygons", "polígonos"),
                                        st.vertexCount, TR("vertices", "vértices"));
                } else {
                    ImGui::TextDisabled("%s", TR("Not baked yet.", "Sin hornear."));
                }
            },
            [](GameObject&) {});
    }

    if (object.navMeshAgent) {
        DrawReflectedComponent<NavMeshAgentComponent>(
            activeScene, object, &GameObject::navMeshAgent, "NavMeshAgent",
            TR("NavMesh Agent", "Agente NavMesh"), RebelUI::Icon::Player, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return !playing && IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { if (!playing) PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { if (!playing) SendObjectToCollab(objId); },
            [this]() { if (!playing) history.BreakMergeChain(); },
            [](GameObject&, const std::string&) {},
            [](GameObject&) {},
            [](GameObject&) {});
    }
}
