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
void Editor::DrawSceneSettingsPanel(bool* pOpen) {
    using namespace ZealUI;
    const std::string title = PanelTitle("Scene Settings", "Ajustes de Escena", "SceneSettings");
    ImGui::Begin(title.c_str(), pOpen);
    SceneSettings();
    ImGui::End();
}

void Editor::SceneSettings() {
    using namespace ZealUI;
    Scene& settings = playing ? playScene : scene;
    const bool trackSceneDiff = !playing && IsInCollabSession();
    const SceneLighting beforeLighting = settings.lighting;
    const DayNightCycle beforeDayNight = settings.dayNight;

    // Lighting Card
    {
        const auto card = RebelUI::BeginComponentCard("SceneLighting", TR("Lighting", "Iluminación"),
                                                      RebelUI::Icon::Light, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##LightingProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Ambient Color", "Color ambiente"));
                auto color = settings.lighting.ambientColor;
                const bool changed =
                    ImGui::ColorEdit3("##AmbientCol", glm::value_ptr(color), ImGuiColorEditFlags_NoInputs);
                if (changed) {
                    const SceneLighting prev = settings.lighting;
                    settings.lighting.ambientColor = color;
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            "Edit Ambient Color", prev, settings.lighting, std::nullopt, std::nullopt,
                            CommandHistory::MakeMergeKey(0u, 9001u)));
                    }
                }

                RebelUI::PropertyLabel(TR("Ambient Intensity", "Intensidad amb."));
                float intensity = settings.lighting.ambientIntensity;
                ImGui::SetNextItemWidth(-1.0f);
                const bool valueChanged = ImGui::SliderFloat("##IntensidadAmbiente", &intensity, ZealConstants::Editor::SceneSettingsPanel::MinAmbientIntensity, ZealConstants::Editor::SceneSettingsPanel::MaxAmbientIntensity, "%.2f");
                if (valueChanged && std::isfinite(intensity)) {
                    const SceneLighting prev = settings.lighting;
                    settings.lighting.ambientIntensity = std::clamp(intensity, 0.0f, 10.0f);
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            "Edit Ambient Intensity", prev, settings.lighting, std::nullopt, std::nullopt,
                            CommandHistory::MakeMergeKey(0u, 9002u)));
                    }
                }

                RebelUI::PropertyLabel(TR("Background", "Fondo"));
                auto bg = settings.lighting.background;
                const bool bgChanged =
                    ImGui::ColorEdit3("##SceneBgCol", glm::value_ptr(bg), ImGuiColorEditFlags_NoInputs);
                if (bgChanged) {
                    const SceneLighting prev = settings.lighting;
                    settings.lighting.background = bg;
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            "Edit Background Color", prev, settings.lighting, std::nullopt, std::nullopt,
                            CommandHistory::MakeMergeKey(0u, 9003u)));
                    }
                }

                ImGui::EndTable();
            }
            RebelUI::EndComponentCard();
        }
    }

    // Atmospheric Fog Card (distance + exponential height + Mie sun scattering)
    {
        bool fogEnabled = settings.lighting.fog.enabled;
        const auto card = RebelUI::BeginComponentCard("AtmosphericFogCard",
            TR("Atmospheric Fog", "Niebla Atmosférica"),
            RebelUI::Icon::World, &fogEnabled, true, false, false);
        if (card.toggledEnabled) {
            const SceneLighting prev = settings.lighting;
            settings.lighting.fog.enabled = fogEnabled;
            if (!playing) {
                PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                    "Toggle Atmospheric Fog", prev, settings.lighting, std::nullopt, std::nullopt, 0ULL));
            }
        }
        if (card.open) {
            if (settings.lighting.fog.enabled) {
                auto applyFogEdit = [&](const char* label, uint64_t mergeId, const SceneFog& nextFog) {
                    const SceneLighting prev = settings.lighting;
                    settings.lighting.fog = nextFog;
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            label, prev, settings.lighting, std::nullopt, std::nullopt, mergeId));
                    }
                };

                // Quick atmospheric presets
                const float btnW = (ImGui::GetContentRegionAvail().x - 12.0f) / 3.0f;
                if (RebelUI::Button(TR("Mist", "Bruma"), {btnW, 22.0f}, RebelUI::Kind::Secondary)) {
                    SceneFog f = settings.lighting.fog;
                    f.color = { 0.66f, 0.76f, 0.88f };
                    f.sunScatterColor = { 1.0f, 0.92f, 0.76f };
                    f.density = 0.012f; f.startDistance = 14.0f; f.heightFalloff = 0.12f;
                    f.baseHeight = 0.0f; f.maxOpacity = 0.88f; f.sunScatterIntensity = 0.45f; f.skyFogBlend = 0.65f;
                    applyFogEdit("Fog Preset: Mist", 0ULL, f);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Heavy", "Densa"), {btnW, 22.0f}, RebelUI::Kind::Secondary)) {
                    SceneFog f = settings.lighting.fog;
                    f.color = { 0.56f, 0.60f, 0.66f };
                    f.sunScatterColor = { 0.82f, 0.84f, 0.88f };
                    f.density = 0.045f; f.startDistance = 4.0f; f.heightFalloff = 0.05f;
                    f.baseHeight = 0.0f; f.maxOpacity = 0.96f; f.sunScatterIntensity = 0.25f; f.skyFogBlend = 0.90f;
                    applyFogEdit("Fog Preset: Heavy", 0ULL, f);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Sunset", "Atardecer"), {btnW, 22.0f}, RebelUI::Kind::Secondary)) {
                    SceneFog f = settings.lighting.fog;
                    f.color = { 0.78f, 0.52f, 0.44f };
                    f.sunScatterColor = { 1.0f, 0.72f, 0.35f };
                    f.density = 0.018f; f.startDistance = 10.0f; f.heightFalloff = 0.10f;
                    f.baseHeight = 0.0f; f.maxOpacity = 0.90f; f.sunScatterIntensity = 0.85f; f.skyFogBlend = 0.75f;
                    applyFogEdit("Fog Preset: Sunset", 0ULL, f);
                }
                ImGui::Spacing();

                if (ImGui::BeginTable("##FogProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                    SceneFog edited = settings.lighting.fog;
                    RebelUI::PropertyLabel(TR("Fog Color", "Color niebla"));
                    if (ImGui::ColorEdit3("##FogCol", glm::value_ptr(edited.color), ImGuiColorEditFlags_NoInputs))
                        applyFogEdit("Edit Fog Color", CommandHistory::MakeMergeKey(0u, 9101u), edited);

                    RebelUI::PropertyLabel(TR("Sun Scatter", "Dispersión sol"));
                    if (ImGui::ColorEdit3("##FogSunCol", glm::value_ptr(edited.sunScatterColor), ImGuiColorEditFlags_NoInputs))
                        applyFogEdit("Edit Fog Scatter Color", CommandHistory::MakeMergeKey(0u, 9102u), edited);

                    RebelUI::PropertyLabel(TR("Density", "Densidad"));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##FogDensity", &edited.density, ZealConstants::Editor::SceneSettingsPanel::MinFogDensity, ZealConstants::Editor::SceneSettingsPanel::MaxFogDensity, "%.4f"))
                        applyFogEdit("Edit Fog Density", CommandHistory::MakeMergeKey(0u, 9103u), edited);

                    RebelUI::PropertyLabel(TR("Start Dist.", "Inicio dist."));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::DragFloat("##FogStart", &edited.startDistance, ZealConstants::Editor::SceneSettingsPanel::StepFogStart, ZealConstants::Editor::SceneSettingsPanel::MinFogStart, ZealConstants::Editor::SceneSettingsPanel::MaxFogStart, "%.1f m"))
                        applyFogEdit("Edit Fog Start", CommandHistory::MakeMergeKey(0u, 9104u), edited);

                    RebelUI::PropertyLabel(TR("Height Falloff", "Caída altura"));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##FogFalloff", &edited.heightFalloff, ZealConstants::Editor::SceneSettingsPanel::MinFogFalloff, ZealConstants::Editor::SceneSettingsPanel::MaxFogFalloff, "%.3f"))
                        applyFogEdit("Edit Fog Height Falloff", CommandHistory::MakeMergeKey(0u, 9105u), edited);

                    RebelUI::PropertyLabel(TR("Base Height", "Altura base"));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::DragFloat("##FogBaseH", &edited.baseHeight, ZealConstants::Editor::SceneSettingsPanel::StepFogBaseHeight, ZealConstants::Editor::SceneSettingsPanel::MinFogBaseHeight, ZealConstants::Editor::SceneSettingsPanel::MaxFogBaseHeight, "%.1f m"))
                        applyFogEdit("Edit Fog Base Height", CommandHistory::MakeMergeKey(0u, 9106u), edited);

                    RebelUI::PropertyLabel(TR("Max Opacity", "Opacidad máx."));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##FogMaxOp", &edited.maxOpacity, ZealConstants::Editor::SceneSettingsPanel::MinFogOpacity, ZealConstants::Editor::SceneSettingsPanel::MaxFogOpacity, "%.2f"))
                        applyFogEdit("Edit Fog Max Opacity", CommandHistory::MakeMergeKey(0u, 9107u), edited);

                    RebelUI::PropertyLabel(TR("Sun Glow", "Brillo solar"));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##FogSunGlow", &edited.sunScatterIntensity, ZealConstants::Editor::SceneSettingsPanel::MinFogSunGlow, ZealConstants::Editor::SceneSettingsPanel::MaxFogSunGlow, "%.2f"))
                        applyFogEdit("Edit Fog Sun Glow", CommandHistory::MakeMergeKey(0u, 9108u), edited);

                    RebelUI::PropertyLabel(TR("Sky Blend", "Mezcla cielo"));
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##FogSkyBlend", &edited.skyFogBlend, ZealConstants::Editor::SceneSettingsPanel::MinFogSkyBlend, ZealConstants::Editor::SceneSettingsPanel::MaxFogSkyBlend, "%.2f"))
                        applyFogEdit("Edit Fog Sky Blend", CommandHistory::MakeMergeKey(0u, 9109u), edited);

                    ImGui::EndTable();
                }
            } else {
                ImGui::TextDisabled("%s", TR("Enable the checkbox above for distance & height fog.",
                                             "Activa la casilla superior para niebla de distancia y altura."));
            }
            RebelUI::EndComponentCard();
        }
    }

    // Day/Night Cycle Card
    {
        bool cycle = settings.dayNight.enabled;
        const auto card = RebelUI::BeginComponentCard("DayNightCard", TR("Day / Night Cycle", "Ciclo Día / Noche"),
                                                      RebelUI::Icon::World, &cycle, true, false, false);
        if (card.toggledEnabled) {
            Scene candidate = settings;
            candidate.dayNight.enabled = cycle;
            bool createdLights = false;
            if (cycle) {
                auto isValidDirLight = [](const Scene& s, uint32_t id) {
                    const GameObject* obj = s.Find(id);
                    return obj && obj->light && obj->light->type == LightType::Directional;
                };
                if (!isValidDirLight(candidate, candidate.dayNight.sun)) {
                    uint32_t foundSun = 0;
                    for (const GameObject& obj : candidate.objects) {
                        if (obj.light && obj.light->type == LightType::Directional && obj.id != candidate.dayNight.moon) {
                            foundSun = obj.id;
                            break;
                        }
                    }
                    if (foundSun != 0) {
                        candidate.dayNight.sun = foundSun;
                    } else if (candidate.objects.size() < ZealConstants::Scene::MaxObjects) {
                        GameObject sunObj;
                        sunObj.name = "Sun";
                        sunObj.mesh.clear();
                        sunObj.light = LightComponent{};
                        sunObj.light->type = LightType::Directional;
                        candidate.dayNight.sun = candidate.Add(std::move(sunObj));
                        createdLights = true;
                    }
                }
                if (!isValidDirLight(candidate, candidate.dayNight.moon) || candidate.dayNight.moon == candidate.dayNight.sun) {
                    uint32_t foundMoon = 0;
                    for (const GameObject& obj : candidate.objects) {
                        if (obj.light && obj.light->type == LightType::Directional && obj.id != candidate.dayNight.sun) {
                            foundMoon = obj.id;
                            break;
                        }
                    }
                    if (foundMoon != 0) {
                        candidate.dayNight.moon = foundMoon;
                    } else if (candidate.objects.size() < ZealConstants::Scene::MaxObjects) {
                        GameObject moonObj;
                        moonObj.name = "Moon";
                        moonObj.mesh.clear();
                        moonObj.light = LightComponent{};
                        moonObj.light->type = LightType::Directional;
                        moonObj.light->color = {0.78f, 0.85f, 1.0f};
                        moonObj.light->intensity = 0.24f;
                        candidate.dayNight.moon = candidate.Add(std::move(moonObj));
                        createdLights = true;
                    }
                }
            } else {
                previewDayNightInEditor = false;
            }
            try {
                candidate.ValidateHierarchy();
                candidate.UpdateDayNight(0);
                Remember();
                settings = std::move(candidate);
                if (createdLights && trackSceneDiff) {
                    SendSceneSnapshotToCollab();
                }
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        if (card.open) {
            if (settings.dayNight.enabled) {
                if (ImGui::BeginTable("##CycleProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                    RebelUI::PropertyLabel(TR("Sun Angle", "Ángulo solar"));
                    float angle = settings.dayNight.angle;
                    ImGui::SetNextItemWidth(-1.0f);
                    const bool moved = ImGui::SliderFloat("##Hora", &angle, ZealConstants::Editor::SceneSettingsPanel::MinDayAngleDegrees, ZealConstants::Editor::SceneSettingsPanel::MaxDayAngleDegrees, "%.0f deg");
                    if (ImGui::IsItemActivated())
                        Remember();
                    if (moved && std::isfinite(angle)) {
                        settings.dayNight.angle = angle;
                        settings.UpdateDayNight(0);
                    }

                    RebelUI::PropertyLabel(TR("Speed", "Velocidad"));
                    const float safeDur = std::clamp(settings.dayNight.duration,
                                                     ZealConstants::Editor::SceneSettingsPanel::MinCycleDuration,
                                                     ZealConstants::Editor::SceneSettingsPanel::MaxCycleDuration);
                    float speedDegPerSec = 360.0f / safeDur;
                    ImGui::SetNextItemWidth(-1.0f);
                    const bool speedChanged = ImGui::SliderFloat("##CycleSpeed", &speedDegPerSec, 0.5f, 120.0f, "%.1f deg/s");
                    if (ImGui::IsItemActivated())
                        Remember();
                    if (speedChanged && std::isfinite(speedDegPerSec)) {
                        settings.dayNight.duration = std::clamp(360.0f / std::max(speedDegPerSec, 0.036f),
                                                                ZealConstants::Editor::SceneSettingsPanel::MinCycleDuration,
                                                                ZealConstants::Editor::SceneSettingsPanel::MaxCycleDuration);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(TR("Full day cycle: %.1f s", "Ciclo completo: %.1f s"), settings.dayNight.duration);
                    }

                    if (!playing) {
                        RebelUI::PropertyLabel(TR("Preview", "Previsualizar"));
                        RebelUI::ToggleSwitch("##CyclePreview", &previewDayNightInEditor);
                    }

                    ImGui::EndTable();
                }
                ImGui::Spacing();
                const float btnW = (ImGui::GetContentRegionAvail().x - 12.0f) / 3.0f;
                if (RebelUI::Button(TR("Day", "Día"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 0;
                    settings.UpdateDayNight(0);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Sunset", "Atardecer"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 80;
                    settings.UpdateDayNight(0);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (RebelUI::Button(TR("Night", "Noche"), {btnW, 24.0f}, RebelUI::Kind::Secondary)) {
                    Remember();
                    settings.dayNight.angle = 180;
                    settings.UpdateDayNight(0);
                }
                ImGui::Spacing();
                ImGui::TextDisabled(TR("Full cycle: %.0f s. Play animates automatically.",
                                       "Ciclo completo: %.0f s. Play lo anima automáticamente."),
                                    settings.dayNight.duration);
            } else {
                ImGui::TextDisabled("%s", TR("Enable the checkbox above to auto-setup and animate sun & moon.",
                                             "Activa la casilla superior para crear y animar sol y luna."));
            }
            RebelUI::EndComponentCard();
        }
    }

    // Scene Save / Quick Info Card
    {
        const auto card = RebelUI::BeginComponentCard("SceneInfoCard", TR("Scene File", "Archivo de Escena"),
                                                      RebelUI::Icon::Scene, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##SceneFileProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Scene Name", "Nombre"));
                ImGui::InputText("##SceneSettingsName", sceneName, sizeof(sceneName));

                RebelUI::PropertyLabel(TR("Grid", "Rejilla"));
                bool grid = settings.view.showGrid;
                if (RebelUI::ToggleSwitch("##SceneGridToggle", &grid)) {
                    const SceneView prev = settings.view;
                    settings.view.showGrid = grid;
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            "Toggle Grid", std::nullopt, std::nullopt, prev, settings.view, 0ULL));
                    }
                }

                RebelUI::PropertyLabel(TR("Wire Selection", "Borde selección"));
                bool hi = settings.view.highlightSelection;
                if (RebelUI::ToggleSwitch("##SceneHiToggle", &hi)) {
                    const SceneView prev = settings.view;
                    settings.view.highlightSelection = hi;
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            "Toggle Selection Highlight", std::nullopt, std::nullopt, prev, settings.view, 0ULL));
                    }
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            if (RebelUI::Button(TR("Save Scene", "Guardar escena"), {ImGui::GetContentRegionAvail().x, 26.0f},
                                RebelUI::Kind::Secondary, false, RebelUI::Icon::Save)) {
                SaveScene();
            }
            RebelUI::EndComponentCard();
        }
    }

    // Render Pipeline (HDR/Bloom/FXAA/CSM/SSAO) + GPU Profiler Card
    {
        const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
            "RenderPipelineCard", TR("Render Pipeline & GPU Profiler", "Pipeline Render y Profiler GPU"),
            RebelUI::Icon::Light, nullptr, false, false, true);
        if (card.open) {
            if (ImGui::BeginTable("##RenderPipeProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                auto applyPipeEdit = [&](const char* label, uint64_t mergeId, const SceneLighting& nextLighting) {
                    const SceneLighting prev = settings.lighting;
                    settings.lighting = nextLighting;
                    renderer.ApplySceneLighting(settings.lighting);
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySceneSettingsCommand>(
                            label, prev, settings.lighting, std::nullopt, std::nullopt, mergeId));
                    }
                };

                SceneLighting editedPipe = settings.lighting;
                RebelUI::PropertyLabel(TR("Shadows (CSM)", "Sombras (CSM)"));
                if (RebelUI::ToggleSwitch("##PipeShadows", &editedPipe.shadowsEnabled))
                    applyPipeEdit("Toggle Shadows", 0ULL, editedPipe);
                RebelUI::PropertyLabel("SSAO");
                if (RebelUI::ToggleSwitch("##PipeSSAO", &editedPipe.ssaoEnabled))
                    applyPipeEdit("Toggle SSAO", 0ULL, editedPipe);
                RebelUI::PropertyLabel("Skybox");
                if (RebelUI::ToggleSwitch("##PipeSky", &editedPipe.skyboxEnabled))
                    applyPipeEdit("Toggle Skybox", 0ULL, editedPipe);
                RebelUI::PropertyLabel("Bloom (HDR)");
                if (RebelUI::ToggleSwitch("##PipeBloom", &editedPipe.bloomEnabled))
                    applyPipeEdit("Toggle Bloom", 0ULL, editedPipe);
                RebelUI::PropertyLabel("FXAA");
                if (RebelUI::ToggleSwitch("##PipeFXAA", &editedPipe.fxaaEnabled))
                    applyPipeEdit("Toggle FXAA", 0ULL, editedPipe);
                RebelUI::PropertyLabel(TR("Impostors", "Impostores"));
                RebelUI::ToggleSwitch("##PipeImpostors", &renderer.impostorsEnabled);
                if (renderer.impostorsEnabled) {
                    RebelUI::PropertyLabel(TR("Force Impostors", "Forzar Impostor"));
                    RebelUI::ToggleSwitch("##PipeForceImp", &renderer.forceImpostors);
                    RebelUI::PropertyLabel(TR("Impostor Dist.", "Dist. Impostor"));
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::SliderFloat("##PipeImpDist", &renderer.impostorDistanceScale, ZealConstants::Editor::SceneSettingsPanel::MinImpostorDistanceScale, ZealConstants::Editor::SceneSettingsPanel::MaxImpostorDistanceScale, "%.2fx");
                }
                RebelUI::PropertyLabel("GPU Culling (MDI)");
                RebelUI::ToggleSwitch("##PipeGpuDriven", &renderer.gpuDrivenEnabled);
                if (renderer.gpuDrivenEnabled) {
                    RebelUI::PropertyLabel("Frustum Cull");
                    RebelUI::ToggleSwitch("##PipeFrustum", &renderer.gpuFrustumCulling);
                    RebelUI::PropertyLabel("Hi-Z Occlusion");
                    RebelUI::ToggleSwitch("##PipeHiZ", &renderer.gpuHiZCulling);
                    RebelUI::PropertyLabel(TR("Freeze Cull Cam", "Congelar Culling"));
                    RebelUI::ToggleSwitch("##PipeFreezeCull", &renderer.freezeCullingCamera);
                }
                RebelUI::PropertyLabel("Clustered F+");
                RebelUI::ToggleSwitch("##PipeClustered", &renderer.clusteredForwardEnabled);
                if (renderer.clusteredForwardEnabled) {
                    RebelUI::PropertyLabel("Light Heatmap");
                    RebelUI::ToggleSwitch("##PipeHeatmap", &renderer.clusterHeatmap);
                }

                RebelUI::PropertyLabel(TR("Exposure", "Exposición"));
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::SliderFloat("##PipeExposure", &editedPipe.exposure, ZealConstants::Editor::SceneSettingsPanel::MinExposure, ZealConstants::Editor::SceneSettingsPanel::MaxExposure, "%.2f") &&
                    std::isfinite(editedPipe.exposure)) {
                    editedPipe.exposure = std::clamp(editedPipe.exposure, ZealConstants::Editor::SceneSettingsPanel::MinExposure, ZealConstants::Editor::SceneSettingsPanel::MaxExposure);
                    applyPipeEdit("Edit Exposure", CommandHistory::MakeMergeKey(0u, 9201u), editedPipe);
                }
                if (settings.lighting.bloomEnabled) {
                    RebelUI::PropertyLabel("Bloom Thresh");
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##PipeBloomTh", &editedPipe.bloomThreshold, ZealConstants::Editor::SceneSettingsPanel::MinBloomThreshold, ZealConstants::Editor::SceneSettingsPanel::MaxBloomThreshold, "%.2f") &&
                        std::isfinite(editedPipe.bloomThreshold)) {
                        editedPipe.bloomThreshold = std::clamp(editedPipe.bloomThreshold, ZealConstants::Editor::SceneSettingsPanel::MinBloomThreshold, ZealConstants::Editor::SceneSettingsPanel::MaxBloomThreshold);
                        applyPipeEdit("Edit Bloom Threshold", CommandHistory::MakeMergeKey(0u, 9202u), editedPipe);
                    }
                    RebelUI::PropertyLabel("Bloom Int.");
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##PipeBloomInt", &editedPipe.bloomIntensity, ZealConstants::Editor::SceneSettingsPanel::MinBloomIntensity, ZealConstants::Editor::SceneSettingsPanel::MaxBloomIntensity, "%.2f") &&
                        std::isfinite(editedPipe.bloomIntensity)) {
                        editedPipe.bloomIntensity = std::clamp(editedPipe.bloomIntensity, ZealConstants::Editor::SceneSettingsPanel::MinBloomIntensity, ZealConstants::Editor::SceneSettingsPanel::MaxBloomIntensity);
                        applyPipeEdit("Edit Bloom Intensity", CommandHistory::MakeMergeKey(0u, 9203u), editedPipe);
                    }
                }
                ImGui::EndTable();
            }
            ImGui::Separator();
            const RenderStats& st = renderer.Stats();
            ImGui::Text("GPU Total: %.2f ms  |  Draws: %u (Imp: %u)", st.totalGpuMs, st.drawCalls, st.impostorDraws);
            if (renderer.gpuDrivenEnabled) {
                const GpuCullStats& cs = st.cullStats;
                ImGui::TextDisabled("GPU Cull: %u sub | %u frust | %u Hi-Z | %u vis",
                    cs.submitted, cs.frustumCulled, cs.hiZCulled, cs.visibleGeometry + cs.visibleImpostors);
                ImGui::TextDisabled("LOD0: %u | LOD1: %u | LOD2: %u | Imp: %u",
                    cs.lod0Count, cs.lod1Count, cs.lod2Count, cs.visibleImpostors);
            }
            ImGui::TextDisabled("Shadows: %.2f ms | PrePass: %.2f ms | SSAO: %.2f ms", st.shadowsMs, st.prepassMs, st.ssaoMs);
            ImGui::TextDisabled("Scene:   %.2f ms | PostFX:  %.2f ms", st.sceneMs, st.postFxMs);
            if (RebelUI::Button(TR("Open Full Profiler Graph (F7)", "Abrir Profiler con gráficas (F7)"),
                                ImVec2(-1.0f, 24.0f), RebelUI::Kind::Secondary)) {
                if (EditorPanel* profPanel = FindPanel("Profiler")) {
                    profPanel->open = true;
                    ImGui::SetWindowFocus("###Profiler");
                }
            }
            RebelUI::EndComponentCard();
        }
    }

    // Selective Time Channels Card (live global & per-channel scales, works directly during Play)
    {
        const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
            "SelectiveTimeChannels", TR("Selective Time (Channels)", "Tiempo Selectivo (Canales)"),
            RebelUI::Icon::Play, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##TimeChannelProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Global Scale", "Escala Global"));
                float globalScale = Time::GetTimeScale();
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::SliderFloat("##GlobalTimeScale", &globalScale, 0.0f, 3.0f, "%.2fx")) {
                    Time::SetTimeScale(globalScale);
                }

                const struct {
                    const char* label;
                    const char* id;
                    TimeChannelId channel;
                } channels[5] = {
                    {"World (0)", "##TimeChWorld", TimeChannels::World},
                    {"Player (1)", "##TimeChPlayer", TimeChannels::Player},
                    {"Enemies (2)", "##TimeChEnemies", TimeChannels::Enemies},
                    {"Effects (3)", "##TimeChEffects", TimeChannels::Effects},
                    {"UI (4)", "##TimeChUI", TimeChannels::UI}
                };
                for (int i = 0; i < 5; ++i) {
                    RebelUI::PropertyLabel(channels[i].label);
                    float chScale = Time::GetChannelScale(channels[i].channel);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat(channels[i].id, &chScale, 0.0f, 3.0f,
                                           chScale <= 0.02f ? "0.00x (FROZEN)" : "%.2fx")) {
                        Time::SetChannelScale(channels[i].channel, chScale);
                    }
                }
                ImGui::EndTable();
            }
            const float btnW = (ImGui::GetContentRegionAvail().x - 12.0f) / 3.0f;
            if (RebelUI::Button(TR("Freeze FX", "Congelar FX"), {btnW, 22.0f}, RebelUI::Kind::Secondary)) {
                const float cur = Time::GetChannelScale(TimeChannels::Effects);
                Time::SetChannelScale(TimeChannels::Effects, cur > 0.02f ? 0.0f : 1.0f);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Slow Enemies", "Lento Enem."), {btnW, 22.0f}, RebelUI::Kind::Secondary)) {
                const float cur = Time::GetChannelScale(TimeChannels::Enemies);
                Time::SetChannelScale(TimeChannels::Enemies, cur > 0.5f ? 0.25f : 1.0f);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (RebelUI::Button(TR("Reset 1x", "Reset 1x"), {btnW, 22.0f}, RebelUI::Kind::Utility)) {
                Time::SetTimeScale(1.0f);
                Time::SetChannelScale(TimeChannels::World, 1.0f);
                Time::SetChannelScale(TimeChannels::Player, 1.0f);
                Time::SetChannelScale(TimeChannels::Enemies, 1.0f);
                Time::SetChannelScale(TimeChannels::Effects, 1.0f);
                Time::SetChannelScale(TimeChannels::UI, 1.0f);
            }
            RebelUI::EndComponentCard();
        }
    }

    // Destruction Budget Card (single scene-wide debris cap instead of repeating per DestructibleComponent)
    {
        const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
            "SceneDestruction", TR("Destruction (Global)", "Destrucción (Global)"),
            RebelUI::Icon::Cube, nullptr, true, false, false);
        if (card.open) {
            if (ImGui::BeginTable("##DestructionGlobalProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                RebelUI::PropertyLabel(TR("Max Debris", "Máx. Escombros"));
                int maxDebris = settings.maxActiveDebris;
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::SliderInt("##SceneMaxActiveDebris", &maxDebris, 16, 4096)) {
                    maxDebris = std::clamp(maxDebris, 1, 4096);
                    settings.maxActiveDebris = maxDebris;
                    if (playing) {
                        destructionWorld.SetMaxActiveDebris(maxDebris);
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", TR("Scene-wide cap on detached fracture shards alive at once.",
                                               "Límite global en escena de fragmentos de fractura activos a la vez."));
                }
                ImGui::EndTable();
            }
            if (playing) {
                ImGui::TextDisabled("%s: %zu / %d", TR("Active Debris", "Escombros activos"),
                                    destructionWorld.ActiveDebrisCount(), destructionWorld.GetMaxActiveDebris());
            }
            RebelUI::EndComponentCard();
        }
    }

    // Audio Mixer Card (Master / SFX / Music / Voice buses)
    {
        const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
            "AudioMixer", TR("Audio Mixer (Buses)", "Mezclador de Audio (Buses)"), RebelUI::Icon::Play, nullptr, true,
            false, false);
        if (card.open) {
            if (ImGui::BeginTable("##AudioMixerProps", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                const struct {
                    const char* label;
                    const char* id;
                    AudioBus bus;
                } buses[4] = {
                    {"Master", "##BusMaster", AudioBus::Master},
                    {"SFX", "##BusSFX", AudioBus::SFX},
                    {"Music", "##BusMusic", AudioBus::Music},
                    {"Voice", "##BusVoice", AudioBus::Voice}
                };
                for (int i = 0; i < 4; ++i) {
                    RebelUI::PropertyLabel(buses[i].label);
                    float vol = audioEngine.GetBusVolume(buses[i].bus);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat(buses[i].id, &vol, 0.0f, 1.5f, "%.2f")) {
                        audioEngine.SetBusVolume(buses[i].bus, vol);
                    }
                }
                ImGui::EndTable();
            }
            if (RebelUI::Button(TR("Stop All Sounds", "Detener todos los sonidos"),
                                {ImGui::GetContentRegionAvail().x, 22.0f}, RebelUI::Kind::Utility)) {
                audioEngine.StopAll();
            }
            RebelUI::EndComponentCard();
        }
    }

    if (trackSceneDiff) {
        const bool lightingChanged = beforeLighting.position != settings.lighting.position ||
                                     beforeLighting.background != settings.lighting.background ||
                                     beforeLighting.ambientColor != settings.lighting.ambientColor ||
                                     beforeLighting.ambientIntensity != settings.lighting.ambientIntensity ||
                                     beforeLighting.fog != settings.lighting.fog ||
                                     beforeLighting.shadowsEnabled != settings.lighting.shadowsEnabled ||
                                     beforeLighting.ssaoEnabled != settings.lighting.ssaoEnabled ||
                                     beforeLighting.skyboxEnabled != settings.lighting.skyboxEnabled ||
                                     beforeLighting.bloomEnabled != settings.lighting.bloomEnabled ||
                                     beforeLighting.fxaaEnabled != settings.lighting.fxaaEnabled ||
                                     beforeLighting.exposure != settings.lighting.exposure ||
                                     beforeLighting.bloomThreshold != settings.lighting.bloomThreshold ||
                                     beforeLighting.bloomIntensity != settings.lighting.bloomIntensity ||
                                     beforeDayNight.enabled != settings.dayNight.enabled ||
                                     beforeDayNight.angle != settings.dayNight.angle ||
                                     beforeDayNight.duration != settings.dayNight.duration;
        if (lightingChanged) {
            SendSceneSettingsToCollab();
        }
    }
}


namespace
{
    class SceneSettingsWindowPanel final : public EditorPanel
    {
    public:
        const char* Id() const override { return "SceneSettings"; }
        const char* Name() const override { return ZealUI::TR("Scene Settings", "Ajustes de Escena"); }
        bool DisableDuringPlay() const override { return false; }
        void Draw(Editor& editor, float) override { editor.DrawSceneSettingsPanel(&open); }
    };
}

std::unique_ptr<EditorPanel> CreateSceneSettingsPanel() { return std::make_unique<SceneSettingsWindowPanel>(); }