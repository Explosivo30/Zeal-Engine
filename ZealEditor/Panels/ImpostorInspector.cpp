#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace ZealEditorUtil;

void Editor::DrawMeshImpostorInspector(const std::string& meshKey) {
    using namespace ZealUI;

    static std::string lastMeshKey;
    static ImpostorBakeSettings settings;
    static int previewChannel = 0; // 0 = Albedo, 1 = Normal+Depth

    const ImpostorAsset* existing = assets.GetImpostor(meshKey);
    if (lastMeshKey != meshKey) {
        lastMeshKey = meshKey;
        settings = ImpostorBakeSettings{};
        if (existing) {
            settings.gridSize = existing->gridSize;
            settings.atlasSize = existing->atlasSize;
            settings.hemiOctahedron = existing->hemiOctahedron;
            settings.screenSizeThreshold = existing->screenSizeThreshold;
            settings.compressKtx2 = (existing->albedoAtlasKey.size() >= 5 &&
                existing->albedoAtlasKey.compare(existing->albedoAtlasKey.size() - 5, 5, ".ktx2") == 0);
        }
    }

    ImGui::Spacing();
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "OctahedralImpostor", TR("Octahedral Impostor (LOD)", "Impostor Octaédrico (LOD)"),
        RebelUI::Icon::Cube, nullptr, false, false, true);
    if (!card.open) {
        return;
    }

    if (ImGui::BeginTable("##ImpostorBakeProps", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

        const char* gridLabels[] = { "8 x 8 (64 views)", "12 x 12 (144 views)" };
        int gridIdx = (settings.gridSize >= 12) ? 1 : 0;
        RebelUI::PropertyLabel(TR("Grid", "Rejilla"));
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("##ImpGrid", &gridIdx, gridLabels, 2)) {
            settings.gridSize = (gridIdx == 1) ? 12 : 8;
        }

        const char* atlasLabels[] = { "512 x 512", "1024 x 1024", "2048 x 2048" };
        int atlasIdx = (settings.atlasSize >= 2048) ? 2 : (settings.atlasSize >= 1024 ? 1 : 0);
        RebelUI::PropertyLabel(TR("Atlas Size", "Resolución"));
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("##ImpAtlasSize", &atlasIdx, atlasLabels, 3)) {
            settings.atlasSize = (atlasIdx == 2) ? 2048 : (atlasIdx == 1 ? 1024 : 512);
        }

        RebelUI::PropertyLabel(TR("Hemisphere", "Hemisferio"));
        RebelUI::ToggleSwitch("##ImpHemi", &settings.hemiOctahedron);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Upper hemisphere only (2x angular detail for grounded props). Disable for 360 floating assets.",
                                       "Solo hemisferio superior (doble detalle para árboles/props). Desactiva para objetos flotantes 360."));
        }

        RebelUI::PropertyLabel(TR("LOD Threshold", "Umbral LOD"));
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##ImpThreshold", &settings.screenSizeThreshold, ZealConstants::Editor::ImpostorInspector::MinImpThreshold, ZealConstants::Editor::ImpostorInspector::MaxImpThreshold, "%.3f");

        RebelUI::PropertyLabel("KTX2 (BC7)");
        RebelUI::ToggleSwitch("##ImpKtx2", &settings.compressKtx2);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", TR("Compress baked atlases to GPU BC7 KTX2 (~4x less VRAM).",
                                       "Comprime los atlas horneados a KTX2 BC7 (~4x menos VRAM)."));
        }

        ImGui::EndTable();
    }

    ImGui::Spacing();
    const float fullW = ImGui::GetContentRegionAvail().x;
    const float bakeW = existing ? (fullW - 6.0f) * 0.65f : fullW;

    if (RebelUI::Button(TR("Bake Impostor", "Hornear Impostor"), { bakeW, 26.0f }, RebelUI::Kind::Primary)) {
        // Reuse assigned materials when the currently selected scene object displays this mesh
        std::vector<MaterialAsset> slotMaterials;
        const std::vector<MaterialAsset>* slotPtr = nullptr;
        if (const GameObject* selObj = (selection.Active() != 0) ? scene.Find(selection.Active()) : nullptr) {
            const std::string resolvedObjMesh = (selObj->mesh == "builtin:cube") ? selObj->mesh : assets.ResolveKey(selObj->mesh);
            const std::string resolvedTarget = (meshKey == "builtin:cube") ? meshKey : assets.ResolveKey(meshKey);
            if (resolvedObjMesh == resolvedTarget && (!selObj->materials.empty() || !selObj->texture.empty())) {
                const GpuMesh* gpuMesh = assets.GetGpuMesh(meshKey);
                const std::size_t slotCount = (gpuMesh && !gpuMesh->MaterialNames().empty()) ? gpuMesh->MaterialNames().size() : 1;
                slotMaterials.resize(slotCount);
                for (std::size_t s = 0; s < slotCount; ++s) {
                    const MaterialAsset* loaded = (s < selObj->materials.size() && !selObj->materials[s].empty())
                        ? assets.GetMaterial(selObj->materials[s]) : nullptr;
                    if (loaded) {
                        slotMaterials[s] = *loaded;
                    } else {
                        slotMaterials[s].albedoColor = selObj->color;
                        slotMaterials[s].albedoMap = selObj->texture;
                        slotMaterials[s].doubleSided = selObj->doubleSided;
                        slotMaterials[s].alphaCutoff = selObj->alphaCutoff;
                        slotMaterials[s].queue = selObj->alphaCutoff > 0.001f ? RenderQueue::AlphaCutout : RenderQueue::Opaque;
                    }
                }
                slotPtr = &slotMaterials;
            }
        }

        ImpostorAsset baked;
        if (renderer.BakeImpostorForMesh(meshKey, assets, settings, baked, slotPtr)) {
            const std::string msg = "Impostor baked (" + std::to_string(baked.gridSize) + "x" +
                std::to_string(baked.gridSize) + " @ " + std::to_string(baked.atlasSize) + "px)";
            Log(msg);
            Notify(msg, ToastKind::Success, 2.5f);
            existing = assets.GetImpostor(meshKey);
        } else {
            Log("Failed to bake octahedral impostor for: " + meshKey);
            Notify("Impostor bake failed", ToastKind::Error, 2.5f);
        }
    }

    if (existing) {
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Clear", "Borrar"), { fullW - bakeW - 6.0f, 26.0f }, RebelUI::Kind::Utility)) {
            if (assets.DeleteImpostor(meshKey)) {
                Notify(TR("Impostor cleared", "Impostor eliminado"), ToastKind::Info, 2.0f);
                existing = nullptr;
            }
        }
    }

    if (existing) {
        ImGui::Spacing();
        ImGui::TextDisabled("%dx%d | %dpx | %s | R:%.2f M:%.2f",
            existing->gridSize,
            existing->gridSize,
            existing->atlasSize,
            existing->hemiOctahedron ? TR("Hemisphere", "Hemisferio") : TR("Full Sphere", "Esfera 360"),
            existing->roughness,
            existing->metallic);

        const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
        if (RebelUI::Button("Albedo", { halfW, 20.0f },
                            previewChannel == 0 ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
            previewChannel = 0;
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button("Normal + Depth", { halfW, 20.0f },
                            previewChannel == 1 ? RebelUI::Kind::Secondary : RebelUI::Kind::Utility)) {
            previewChannel = 1;
        }

        const std::string& previewKey = (previewChannel == 0) ? existing->albedoAtlasKey : existing->normalDepthAtlasKey;
        const GLuint previewTex = previewKey.empty() ? 0 : assets.GetTexture(previewKey, false);
        if (previewTex != 0) {
            const float previewW = std::min(220.0f, ImGui::GetContentRegionAvail().x);
            const ImVec2 pMin = ImGui::GetCursorScreenPos();
            const ImVec2 pMax{ pMin.x + previewW, pMin.y + previewW };
            ImDrawList* dl = ImGui::GetWindowDrawList();
            RebelUI::DrawCheckerboard(*dl, pMin, pMax, 10.0f, 4.0f);
            dl->AddImageRounded(static_cast<ImTextureID>(previewTex), pMin, pMax, { 0, 0 }, { 1, 1 }, IM_COL32_WHITE, 4.0f);
            ImGui::Dummy({ previewW, previewW });
        }
    }

    RebelUI::EndComponentCard();
}
