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
    DrawReflectedComponent<LightComponent>(
        scene, object, &GameObject::light, "Light", TR("Light", "Luz"), RebelUI::Icon::Light, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "type" && obj.light && obj.light->type != LightType::Directional &&
                (obj.id == scene.dayNight.sun || obj.id == scene.dayNight.moon)) {
                scene.dayNight.enabled = false;
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::CameraInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<CameraComponent>(
        scene, object, &GameObject::camera, "Camera", TR("Camera", "Cámara"), RebelUI::Icon::Camera, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "main" && obj.camera && obj.camera->main) {
                for (GameObject& other : scene.objects) {
                    if (other.id != obj.id && other.camera && !IsObjectLockedByOther(other.id)) {
                        other.camera->main = false;
                        SendObjectToCollab(other.id);
                    }
                }
            }
        },
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::ColliderInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<ColliderComponent>(
        scene, object, &GameObject::collider, "Collider", TR("Collider", "Colisionador"), RebelUI::Icon::Collider,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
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
    DrawReflectedComponent<RigidBodyComponent>(
        scene, object, &GameObject::rigidBody, "RigidBody", TR("RigidBody", "RigidBody"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::JointInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<JointComponent>(
        scene, object, &GameObject::joint, "PhysicsJoint", TR("Physics Joint", "Articulación Física"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::DestructibleInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<DestructibleComponent>(
        scene, object, &GameObject::destructible, "Destructible",
        TR("Destructible (Voronoi)", "Destructible (Voronoi)"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.destructible) return;
            DestructibleComponent& ds = *obj.destructible;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Anchor Faces", "Caras Ancladas"));
            const std::string beforeJson = Scene::EncodeObjectJson(obj);
            auto anchorBtn = [&](const char* label, std::uint32_t flag) {
                bool on = (ds.anchor & flag) != 0u;
                if (ImGui::Checkbox(label, &on)) {
                    if (on) ds.anchor |= flag;
                    else ds.anchor &= ~flag;
                    const std::string afterJson = Scene::EncodeObjectJson(obj);
                    if (afterJson != beforeJson) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({ obj.id, beforeJson, afterJson });
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Edit Destructible Anchor", std::move(deltas)));
                        SendObjectToCollab(obj.id);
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
                    return;
                }
                const std::string relPath = "Assets/Fractures/" + obj.name + "_" + std::to_string(obj.id) + ".zealfracture";
                const std::filesystem::path outPath = assets.Root() / std::filesystem::u8path(relPath);
                std::filesystem::create_directories(outPath.parent_path());
                baked.Save(outPath);
                ds.bakedAsset = relPath;
                const std::string afterJson = Scene::EncodeObjectJson(obj);
                if (afterJson != beforeJson) {
                    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                    deltas.push_back({ obj.id, beforeJson, afterJson });
                    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Bake Voronoi Fracture", std::move(deltas)));
                    SendObjectToCollab(obj.id);
                }
                Log("Baked Voronoi fracture (" + std::to_string(baked.chunks.size()) + " chunks, " +
                    std::to_string(baked.supportEdges.size()) + " edges) -> " + relPath);
            }
        },
        [](GameObject&) {});
}

void Editor::ClothInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<ClothComponent>(
        scene, object, &GameObject::cloth, "Cloth",
        TR("Cloth (Multithreaded)", "Tela (Multihilo)"), RebelUI::Icon::Mesh,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.cloth) return;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", TR("Fabric Presets", "Presets de Tejido"));
            const float btnW = (ImGui::GetContentRegionAvail().x - 18.0f) * 0.25f;
            auto applyPreset = [&](const char* name, float maxStretch, float stiffness, float sDamp, float damp) {
                const std::string beforeJson = Scene::EncodeObjectJson(obj);
                obj.cloth->maxStretchPercent = maxStretch;
                obj.cloth->stiffnessFactor = stiffness;
                obj.cloth->stretchDamping = sDamp;
                obj.cloth->damping = damp;
                const std::string afterJson = Scene::EncodeObjectJson(obj);
                if (afterJson != beforeJson) {
                    std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                    deltas.push_back({ obj.id, beforeJson, afterJson });
                    PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(std::string("Cloth Preset: ") + name, std::move(deltas)));
                    SendObjectToCollab(obj.id);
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

void Editor::DecalInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<DecalComponent>(
        scene, object, &GameObject::decal, "Decal", TR("Decal (Projected)", "Decal (Proyectado)"), RebelUI::Icon::Cube,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {},
        [](GameObject&) {});
}

void Editor::ParticleSystemInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<ParticleSystemComponent>(
        scene, object, &GameObject::particleSystem, "ParticleSystem", TR("Particle System", "Sistema de Partículas"),
        RebelUI::Icon::Light, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "reset") {
                particleRuntimes[obj.id].Reset();
            }
        },
        [this](GameObject& obj) {
            if (!obj.particleSystem) return;
            const ParticleSystemComponent& ps = *obj.particleSystem;
            ImGui::TextDisabled("%s: %zu / %d", TR("Active", "Activas"), particleRuntimes[obj.id].ActiveCount(),
                                ps.maxParticles);
            ImGui::Spacing();
            const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
            if (RebelUI::Button(TR("Burst +25", "Ráfaga +25"), {halfW, 24.0f}, RebelUI::Kind::Secondary)) {
                particleRuntimes[obj.id].EmitBurst(ps, scene.WorldMatrix(obj.id), 25);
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
    DrawReflectedComponent<AudioListenerComponent>(
        scene, object, &GameObject::audioListener, "AudioListener", TR("Audio Listener", "Oyente de Audio"),
        RebelUI::Icon::Play, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {
            ImGui::TextDisabled("%s", TR("Defines the 3D ear position and orientation in the scene.",
                                         "Define la posición y orientación del oído 3D en la escena."));
        },
        [](GameObject&) {});
}

void Editor::AudioSourceInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<AudioSourceComponent>(
        scene, object, &GameObject::audioSource, "AudioSource", TR("Audio Source", "Fuente de Audio"),
        RebelUI::Icon::Play, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.audioSource) return;
            const AudioSourceComponent& src = *obj.audioSource;
            const Scene& activeScene = playing ? playScene : scene;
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

void Editor::PlayerInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<PlayerComponent>(
        scene, object, &GameObject::player, "Player", TR("Player FPS", "Jugador FPS"), RebelUI::Icon::Player,
        ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [](GameObject&) {
            ImGui::TextDisabled("%s", TR("Object origin marks feet. Camera sits at eye height.",
                                         "El origen marca los pies. La cámara se coloca a la altura de los ojos."));
        },
        [](GameObject&) {});
}

void Editor::SkinnedMeshInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<SkinnedMeshRendererComponent>(
        scene, object, &GameObject::skinnedMesh, "SkinnedMesh", TR("Skinned Mesh (glTF)", "Malla Esquelética (glTF)"),
        RebelUI::Icon::Cube, ActiveSelection(), MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [this](GameObject& obj, const std::string& fieldKey) {
            if (fieldKey == "modelAsset" && obj.skinnedMesh && obj.skinnedMesh->texture.empty() &&
                !obj.skinnedMesh->modelAsset.empty()) {
                obj.skinnedMesh->texture = assets.MatchingTexture(obj.skinnedMesh->modelAsset);
            }
        },
        [this](GameObject& obj) {
            if (obj.skinnedMesh && !obj.skinnedMesh->modelAsset.empty()) {
                if (const SkinnedModelAsset* asset = assets.GetSkinnedAsset(obj.skinnedMesh->modelAsset)) {
                    if (ImGui::Button(TR("Open Animation Studio", "Abrir estudio de animación")))
                        OpenAnimation(obj.id, obj.animator ? obj.animator->animationAsset : "");
                    ImGui::TextDisabled("%s: %zu %s, %zu %s", TR("Info", "Info"), asset->skeleton.bones.size(),
                                        TR("bones", "huesos"), asset->clips.size(), TR("clips", "clips"));
                }
            }
        },
        [](GameObject&) {});
}

void Editor::LightProbeGroupInspector(GameObject& object) {
    using namespace ZealUI;
    DrawReflectedComponent<LightProbeGroupComponent>(
        scene, object, &GameObject::lightProbeGroup, "LightProbeGroup",
        TR("Light Probe Group (SH L2)", "Grupo Light Probes (SH L2)"), RebelUI::Icon::Light, ActiveSelection(),
        MakeAssetFieldContext(),
        [this](uint32_t id) { return IsObjectLockedByOther(id); },
        [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
        [this](uint32_t id) { SendObjectToCollab(id); },
        [this]() { history.BreakMergeChain(); },
        [](GameObject&, const std::string&) {},
        [this](GameObject& obj) {
            if (!obj.lightProbeGroup) return;
            LightProbeGroupComponent& lp = *obj.lightProbeGroup;
            ImGui::TextDisabled("%s: %s", TR("Status", "Estado"),
                                lp.baked ? TR("Baked (SH L2)", "Horneado (SH L2)") : TR("Not baked", "Sin hornear"));
            ImGui::Spacing();
            if (RebelUI::Button(TR("Bake Light Probes", "Hornear Light Probes"),
                                {ImGui::GetContentRegionAvail().x, 26.0f}, RebelUI::Kind::Primary)) {
                const std::string beforeJson = Scene::EncodeObjectJson(obj);
                const glm::vec3 zenith = glm::max(scene.lighting.background * 1.4f + glm::vec3(0.06f, 0.12f, 0.24f),
                                                  glm::vec3(0.04f, 0.08f, 0.18f));
                const glm::vec3 horizon = glm::max(scene.lighting.background * 1.8f + glm::vec3(0.22f, 0.26f, 0.34f),
                                                   glm::vec3(0.18f, 0.22f, 0.28f));
                const glm::vec3 ground(0.07f, 0.06f, 0.055f);
                glm::vec3 sunDir = glm::normalize(glm::vec3(0.5f, 0.85f, 0.35f));
                glm::vec3 sunCol(1.0f, 0.96f, 0.90f);
                for (const GameObject& other : scene.objects) {
                    if (other.light && other.light->enabled && other.light->type == LightType::Directional) {
                        const glm::mat4 w = scene.WorldMatrix(other.id);
                        sunDir = -glm::normalize(glm::mat3(w) * glm::vec3(0.0f, 0.0f, -1.0f));
                        sunCol = other.light->color;
                        break;
                    }
                }
                lp.bakedIrradiance = SphericalHarmonicsL2::BakeSkyAndSun(zenith, horizon, ground, sunDir, sunCol);
                lp.baked = true;
                std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                deltas.push_back({obj.id, beforeJson, Scene::EncodeObjectJson(obj)});
                PushExecutedCommand(std::make_unique<ModifyObjectsCommand>("Bake Light Probes", std::move(deltas), 0ULL));
                history.BreakMergeChain();
                SendObjectToCollab(obj.id);
                Log("Baked LightProbeGroup SH L2 irradiance.");
            }
        },
        [](GameObject&) {});
}

void Editor::AnimatorInspector(GameObject& object) {
    using namespace ZealUI;
    AnimatorComponent& anim = *object.animator;
    const std::string beforeJson = Scene::EncodeObjectJson(object);
    auto commitAnimator = [&](const std::string& actionName, uint64_t mergeKey = 0ULL) {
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
    auto drawUi = [&](auto memberPtr, const char* id, const char* title, RebelUI::Icon icon) {
        using CompT = typename std::remove_reference_t<decltype(object.*memberPtr)>::value_type;
        DrawReflectedComponent<CompT>(
            scene, object, memberPtr, id, title, icon, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { SendObjectToCollab(objId); },
            [this]() { history.BreakMergeChain(); },
            [](GameObject&, const std::string&) {},
            [](GameObject&) {},
            [](GameObject&) {});
    };

    if (object.uiCanvas) drawUi(&GameObject::uiCanvas, "UICanvas", TR("UI Canvas", "Canvas UI"), RebelUI::Icon::Grid);
    if (object.rectTransform) drawUi(&GameObject::rectTransform, "RectTransform", TR("Rect Transform", "Rect Transform"), RebelUI::Icon::Move);
    if (object.uiImage) drawUi(&GameObject::uiImage, "UIImage", TR("UI Image", "Imagen UI"), RebelUI::Icon::Cube);
    if (object.uiText) drawUi(&GameObject::uiText, "UIText", TR("UI Text", "Texto UI"), RebelUI::Icon::Script);
    if (object.uiButton) drawUi(&GameObject::uiButton, "UIButton", TR("UI Button", "Botón UI"), RebelUI::Icon::Plus);
    if (object.uiSlider) drawUi(&GameObject::uiSlider, "UISlider", TR("UI Slider", "Slider UI"), RebelUI::Icon::Snap);
    if (object.uiToggle) drawUi(&GameObject::uiToggle, "UIToggle", TR("UI Toggle", "Toggle UI"), RebelUI::Icon::Snap);
}

void Editor::NavMeshInspectors(GameObject& object) {
    using namespace ZealUI;
    if (object.navMeshSurface) {
        DrawReflectedComponent<NavMeshSurfaceComponent>(
            scene, object, &GameObject::navMeshSurface, "NavMeshSurface",
            TR("NavMesh Surface", "Superficie NavMesh"), RebelUI::Icon::Grid, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { SendObjectToCollab(objId); },
            [this]() { history.BreakMergeChain(); },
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
            scene, object, &GameObject::navMeshAgent, "NavMeshAgent",
            TR("NavMesh Agent", "Agente NavMesh"), RebelUI::Icon::Player, ActiveSelection(), MakeAssetFieldContext(),
            [this](uint32_t objId) { return IsObjectLockedByOther(objId); },
            [this](std::unique_ptr<IEditCommand> cmd) { PushExecutedCommand(std::move(cmd)); },
            [this](uint32_t objId) { SendObjectToCollab(objId); },
            [this]() { history.BreakMergeChain(); },
            [](GameObject&, const std::string&) {},
            [](GameObject&) {},
            [](GameObject&) {});
    }
}
