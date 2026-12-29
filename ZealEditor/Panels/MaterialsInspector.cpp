#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <string>

using namespace ZealEditorUtil;

namespace {

// Reusable live editor for any .zealmat MaterialAsset (shared by MaterialsInspector & Asset Inspector)
void DrawMaterialAssetProperties(const std::string& matKey,
                                 AssetManager& assets,
                                 const AssetFieldContext& matCtx,
                                 const std::function<void(const std::string&)>& logFn) {
    using namespace ZealUI;
    const MaterialAsset* loaded = matKey.empty() ? nullptr : assets.GetMaterial(matKey);
    if (!loaded || !ImGui::BeginTable("##MatProps", 2, ImGuiTableFlags_SizingStretchProp)) {
        return;
    }
    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 108.0f);
    ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);
    MaterialAsset edited = *loaded;
    bool changed = false;

    const char* shaders[] = {"StandardPBR", "StylizedToon", "Unlit", "Custom"};
    int shaderIdx = static_cast<int>(edited.shader);
    RebelUI::PropertyLabel(TR("Shader", "Shader"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##MatShader", &shaderIdx, shaders, 4)) {
        edited.shader = static_cast<MaterialShader>(shaderIdx);
        changed = true;
    }

    const char* queues[] = {"Opaque", "AlphaCutout", "Transparent"};
    int queueIdx = static_cast<int>(edited.queue);
    RebelUI::PropertyLabel(TR("Queue", "Cola"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##MatQueue", &queueIdx, queues, 3)) {
        edited.queue = static_cast<RenderQueue>(queueIdx);
        changed = true;
    }

    RebelUI::PropertyLabel(TR("Albedo", "Albedo"));
    if (ImGui::ColorEdit4("##MatAlbedo", &edited.albedoColor.x, ImGuiColorEditFlags_NoInputs)) {
        changed = true;
    }

    const std::function<void(const char*, const char*, std::string&)> texField =
        [&](const char* label, const char* id, std::string& texKey) {
            RebelUI::PropertyLabel(label);
            AssetFieldOptions texOpts;
            texOpts.allowClear = true;
            texOpts.emptyLabel = "(None)";
            if (DrawAssetField(id, AssetKind::Texture, texKey, matCtx, texOpts)) {
                changed = true;
            }
        };

    texField("Albedo Map", "##MatAlbedoMap", edited.albedoMap);
    if (edited.shader != MaterialShader::Unlit) {
        texField("Normal Map", "##MatNormalMap", edited.normalMap);
    }
    if (edited.shader == MaterialShader::StandardPBR || edited.shader == MaterialShader::Custom) {
        texField("Metal/Rough", "##MatMRMap", edited.metallicRoughnessMap);
        texField("AO Map", "##MatAOMap", edited.aoMap);
        RebelUI::PropertyLabel(TR("Metallic", "Metálico"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderFloat("##MatMetallic", &edited.metallic, ZealConstants::MaterialAsset::MinMetallic, ZealConstants::MaterialAsset::MaxMetallic, "%.2f");
        RebelUI::PropertyLabel(TR("Roughness", "Rugosidad"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderFloat("##MatRoughness", &edited.roughness, ZealConstants::MaterialAsset::MinRoughness, ZealConstants::MaterialAsset::MaxRoughness, "%.2f");
    }
    if (edited.shader == MaterialShader::StylizedToon) {
        RebelUI::PropertyLabel(TR("Toon Steps", "Bandas Toon"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderInt("##MatToonSteps", &edited.toonSteps, ZealConstants::MaterialAsset::MinToonSteps, ZealConstants::MaterialAsset::MaxToonSteps);
        RebelUI::PropertyLabel(TR("Smoothness", "Suavizado"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderFloat("##MatToonSmooth", &edited.toonSmoothness, ZealConstants::MaterialAsset::MinToonSmoothness, ZealConstants::MaterialAsset::MaxToonSmoothness, "%.3f");
        RebelUI::PropertyLabel(TR("Rim Color", "Color Borde"));
        changed |= ImGui::ColorEdit3("##MatRimColor", &edited.rimColor.x, ImGuiColorEditFlags_NoInputs);
        RebelUI::PropertyLabel(TR("Rim Strength", "Fuerza Borde"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderFloat("##MatRimStr", &edited.rimStrength, ZealConstants::MaterialAsset::MinRimStrength, ZealConstants::MaterialAsset::MaxRimStrength, "%.2f");
    }
    if (edited.shader == MaterialShader::Custom) {
        char fragBuf[ZealConstants::Buffers::MaterialsInspector::FragBufCapacity]{};
        Zeal::Platform::CopyString(fragBuf, edited.customFragmentShader);
        RebelUI::PropertyLabel("Frag Shader");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##MatCustomFrag", fragBuf, sizeof(fragBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
            edited.customFragmentShader = fragBuf;
            changed = true;
        }
        char vertBuf[ZealConstants::Buffers::MaterialsInspector::VertBufCapacity]{};
        Zeal::Platform::CopyString(vertBuf, edited.customVertexShader);
        RebelUI::PropertyLabel("Vert Shader");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##MatCustomVert", vertBuf, sizeof(vertBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
            edited.customVertexShader = vertBuf;
            changed = true;
        }
    }

    RebelUI::PropertyLabel(TR("Emissive", "Emisivo"));
    changed |= ImGui::ColorEdit3("##MatEmissive", &edited.emissiveColor.x, ImGuiColorEditFlags_NoInputs);
    RebelUI::PropertyLabel(TR("Emissive Int.", "Int. Emisiva"));
    ImGui::SetNextItemWidth(-1.0f);
    changed |= ImGui::DragFloat("##MatEmissiveInt", &edited.emissiveIntensity, ZealConstants::Editor::MaterialsInspector::StepMatEmissiveInt, ZealConstants::Editor::MaterialsInspector::MinMatEmissiveInt, ZealConstants::Editor::MaterialsInspector::MaxMatEmissiveInt, "%.2f");
    if (edited.queue == RenderQueue::AlphaCutout) {
        RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
        ImGui::SetNextItemWidth(-1.0f);
        changed |= ImGui::SliderFloat("##MatCutoff", &edited.alphaCutoff, ZealConstants::MaterialAsset::MinAlphaCutoff, ZealConstants::MaterialAsset::MaxAlphaCutoff, "%.2f");
    }
    RebelUI::PropertyLabel(TR("Double Sided", "Doble cara"));
    if (RebelUI::ToggleSwitch("##MatDouble", &edited.doubleSided)) {
        changed = true;
    }

    if (changed) {
        try {
            edited.Save(assets.Path(matKey));
            assets.ReloadMaterial(matKey);
        } catch (const std::exception& e) {
            logFn(e.what());
        }
    }
    ImGui::EndTable();
}

} // namespace

void Editor::MaterialsInspector(GameObject& object) {
    using namespace ZealUI;
    const RebelUI::ComponentCardResult card = RebelUI::BeginComponentCard(
        "Materials", TR("Materials (.zealmat)", "Materiales (.zealmat)"), RebelUI::Icon::Cube, nullptr, false, false, true);
    if (!card.open) {
        return;
    }

    const GpuMesh* gpuMesh = !object.mesh.empty() ? assets.GetGpuMesh(object.mesh) : nullptr;
    const SkinnedModelAsset* skinnedAsset =
        (object.skinnedMesh && !object.skinnedMesh->modelAsset.empty())
            ? assets.GetSkinnedAsset(object.skinnedMesh->modelAsset)
            : nullptr;

    const std::vector<std::string>* slotNames = nullptr;
    if (skinnedAsset && !skinnedAsset->materialNames.empty()) {
        slotNames = &skinnedAsset->materialNames;
    } else if (gpuMesh && !gpuMesh->MaterialNames().empty()) {
        slotNames = &gpuMesh->MaterialNames();
    }

    const std::size_t slotCount = (slotNames && !slotNames->empty()) ? slotNames->size() : 1;
    if (object.materials.size() < slotCount) {
        object.materials.resize(slotCount);
    }

    if (skinnedAsset) {
        if (RebelUI::Button(TR("Extract .zealmat Materials from glTF", "Extraer materiales .zealmat de glTF"),
                            {ImGui::GetContentRegionAvail().x, 24.0f}, RebelUI::Kind::Primary)) {
            try {
                const std::string beforeJson = Scene::EncodeObjectJson(object);
                const std::filesystem::path gltfFullPath = assets.Path(object.skinnedMesh->modelAsset);
                const std::filesystem::path outMatDir =
                    assets.Root() / "Assets" / "Materials" / gltfFullPath.stem();
                const std::vector<std::string> extracted =
                    ExtractGltfMaterials(gltfFullPath, outMatDir, assets.Root(), true);
                if (!extracted.empty()) {
                    assets.Scan();
                    object.materials.resize(std::max(object.materials.size(), extracted.size()));
                    for (std::size_t s = 0; s < extracted.size(); ++s) {
                        assets.ReloadMaterial(extracted[s]);
                        const std::string guid = assets.GuidFor(extracted[s]);
                        object.materials[s] = guid.empty() ? extracted[s] : guid;
                    }
                    const std::string afterJson = Scene::EncodeObjectJson(object);
                    if (afterJson != beforeJson) {
                        std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                        deltas.push_back({object.id, beforeJson, afterJson});
                        PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(
                            "Extract glTF Materials", std::move(deltas), 0ULL));
                        history.BreakMergeChain();
                        SendObjectToCollab(object.id);
                    }
                    Log("Extracted " + std::to_string(extracted.size()) + " .zealmat material(s) from glTF.");
                    Notify("glTF materials extracted", ToastKind::Success, 2.0f);
                }
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }
        ImGui::Spacing();
    }

    const AssetFieldContext matCtx = MakeAssetFieldContext();
    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        ImGui::PushID(static_cast<int>(slot));
        const std::string slotLabel = (slotNames && slot < slotNames->size())
            ? ("Slot " + std::to_string(slot) + ": " + (*slotNames)[slot])
            : ("Slot " + std::to_string(slot));
        ImGui::TextDisabled("%s", slotLabel.c_str());

        AssetFieldOptions matOpts;
        matOpts.allowClear = true;
        matOpts.emptyLabel = TR("(Default PBR)", "(PBR por defecto)");
        std::string editedMat = object.materials[slot];
        if (DrawAssetField("##MatSlotField", AssetKind::Material, editedMat, matCtx, matOpts)) {
            AssignMaterialToObject(object.id, slot, editedMat);
        }
        if (RebelUI::Button(TR("+ Create New Material (.zealmat)", "+ Crear nuevo material (.zealmat)"),
                            {ImGui::GetContentRegionAvail().x, 22.0f}, RebelUI::Kind::Secondary)) {
            const std::string baseName =
                SafeName(object.name.empty() ? "Material" : object.name.c_str()) + "_Slot" + std::to_string(slot);
            const std::string relPath = "Assets/Materials/" + baseName + ".zealmat";
            try {
                MaterialAsset fresh;
                fresh.name = baseName;
                if (skinnedAsset && slot < skinnedAsset->embeddedMaterials.size()) {
                    const SkinnedEmbeddedMaterial& emb = skinnedAsset->embeddedMaterials[slot];
                    fresh.name = emb.name.empty() ? baseName : emb.name;
                    fresh.albedoColor = emb.albedoColor;
                    fresh.metallic = emb.metallic;
                    fresh.roughness = emb.roughness;
                    fresh.emissiveColor = emb.emissiveColor;
                    fresh.emissiveIntensity = emb.emissiveIntensity;
                    fresh.alphaCutoff = emb.alphaCutoff;
                    fresh.doubleSided = emb.doubleSided;
                    if (emb.transparent) fresh.queue = RenderQueue::Transparent;
                    else if (emb.alphaCutout) fresh.queue = RenderQueue::AlphaCutout;
                    fresh.albedoMap = emb.albedoTextureUri;
                    fresh.normalMap = emb.normalTextureUri;
                    fresh.metallicRoughnessMap = emb.metallicRoughnessTextureUri;
                    fresh.aoMap = emb.occlusionTextureUri;
                    fresh.emissiveMap = emb.emissiveTextureUri;
                } else {
                    fresh.albedoColor = object.skinnedMesh ? object.skinnedMesh->color : object.color;
                    fresh.albedoMap = object.skinnedMesh ? object.skinnedMesh->texture : object.texture;
                    fresh.doubleSided = object.doubleSided;
                }
                fresh.Save(assets.Root() / relPath);
                assets.Scan();
                const std::string guid = assets.GuidFor(relPath);
                AssignMaterialToObject(object.id, slot, guid.empty() ? relPath : guid);
                Log("Created material: " + relPath);
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }

        DrawMaterialAssetProperties(object.materials[slot], assets, matCtx,
                                    [this](const std::string& msg) { Log(msg); });
        if (slot + 1 < slotCount) {
            ImGui::Separator();
        }
        ImGui::PopID();
    }
    RebelUI::EndComponentCard();
}

void Editor::DrawAssetInspector(const std::string& assetKey) {
    using namespace ZealUI;
    const ThemePalette pal = BuildPalette();

    const AssetEntry* found = nullptr;
    for (const AssetEntry& e : assets.Entries()) {
        if (e.key == assetKey) {
            found = &e;
            break;
        }
    }
    if (!found) {
        inspectedAssetKey.clear();
        return;
    }

    if (RebelUI::SmallButton(TR("< Back to Object", "< Volver al objeto"))) {
        inspectedAssetKey.clear();
        return;
    }
    ImGui::Spacing();
    ImGui::TextColored(pal.accentHover, "%s", found->label.c_str());
    ImGui::TextColored(pal.textMuted, "%s", found->key.c_str());
    if (!found->guid.empty()) {
        ImGui::TextDisabled("GUID: %s", found->guid.c_str());
    }
    ImGui::Separator();
    ImGui::Spacing();

    if (found->kind == AssetKind::Material) {
        const AssetFieldContext matCtx = MakeAssetFieldContext();
        DrawMaterialAssetProperties(found->key, assets, matCtx, [this](const std::string& msg) { Log(msg); });
        ImGui::Spacing();
        if (selection.Active() != 0 &&
            RebelUI::Button(TR("Apply to Selected Object", "Aplicar al objeto seleccionado"),
                            {ImGui::GetContentRegionAvail().x, 26.0f}, RebelUI::Kind::Primary)) {
            AssignMaterialToObject(selection.Active(), 0, found->guid.empty() ? found->key : found->guid);
            Notify("Material applied", ToastKind::Success, 2.0f);
        }
    } else if (found->kind == AssetKind::Texture) {
        const GLuint tex = assets.GetTexture(found->key, false);
        if (tex != 0) {
            const float previewW = std::min(220.0f, ImGui::GetContentRegionAvail().x);
            const ImVec2 pMin = ImGui::GetCursorScreenPos();
            const ImVec2 pMax{pMin.x + previewW, pMin.y + previewW};
            ImDrawList* dl = ImGui::GetWindowDrawList();
            RebelUI::DrawCheckerboard(*dl, pMin, pMax, 10.0f, 4.0f);
            dl->AddImageRounded(static_cast<ImTextureID>(tex), pMin, pMax, {0, 0}, {1, 1}, IM_COL32_WHITE, 4.0f);
            ImGui::Dummy({previewW, previewW});
            ImGui::Spacing();
        }
        if (const std::optional<Ktx2HeaderInfo> info = assets.GetTextureInfo(found->key)) {
            const double vramKb = static_cast<double>(info->vramBytes) / 1024.0;
            if (vramKb >= 1024.0) {
                ImGui::TextDisabled("%dx%d | %s | %d mips | %.2f MB VRAM",
                    info->width, info->height, CompressedFormatName(info->format), info->mipCount, vramKb / 1024.0);
            } else {
                ImGui::TextDisabled("%dx%d | %s | %d mips | %.1f KB VRAM",
                    info->width, info->height, CompressedFormatName(info->format), info->mipCount, vramKb);
            }
            ImGui::Spacing();

            // Offer one-click BC7 / BC5 / BC1 KTX2 compression for uncompressed source images
            if (info->format == CompressedFormat::None) {
                static int ktxFormatIdx = 0; // 0 = BC7, 1 = BC5, 2 = BC1
                static bool ktxSrgb = true;
                const char* fmtItems[] = { "BC7 (RGBA, 4x VRAM)", "BC5 (Normal Map RG, 4x)", "BC1 (Opaque/Cutout, 6x)" };
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::Combo("##Ktx2Fmt", &ktxFormatIdx, fmtItems, 3)) {
                    ktxSrgb = (ktxFormatIdx != 1);
                }
                if (ktxFormatIdx != 1) {
                    ImGui::Checkbox("sRGB Color Space", &ktxSrgb);
                }
                if (RebelUI::Button(TR("Compress to KTX2 (.ktx2)", "Comprimir a KTX2 (.ktx2)"),
                                    {ImGui::GetContentRegionAvail().x, 24.0f}, RebelUI::Kind::Secondary)) {
                    const CompressedFormat targetFmt = (ktxFormatIdx == 1) ? CompressedFormat::BC5
                        : (ktxFormatIdx == 2) ? CompressedFormat::BC1
                        : CompressedFormat::BC7;
                    try {
                        const std::filesystem::path srcPath = assets.Path(found->key);
                        std::filesystem::path dstPath = srcPath;
                        dstPath.replace_extension(".ktx2");
                        if (CompressImageFileToKtx2(srcPath, dstPath, targetFmt, ktxSrgb, true)) {
                            assets.Scan();
                            const std::string relDst = std::filesystem::relative(dstPath, assets.Root()).generic_string();
                            assets.ReloadTexture(relDst);
                            const auto compressedInfo = assets.GetTextureInfo(relDst);
                            const double savedMb = compressedInfo ? (static_cast<double>(compressedInfo->vramBytes) / (1024.0 * 1024.0)) : 0.0;
                            const std::string msg = "Compressed " + dstPath.filename().string() + " (" +
                                CompressedFormatName(targetFmt) + ", " + std::to_string(static_cast<int>(std::round(savedMb * 100.0)) / 100.0).substr(0, 4) + " MB)";
                            Log(msg);
                            Notify("KTX2 compressed successfully", ToastKind::Success, 2.5f);
                        } else {
                            Notify("KTX2 compression failed", ToastKind::Error, 2.5f);
                        }
                    } catch (const std::exception& e) {
                        Log(e.what());
                    }
                }
                ImGui::Spacing();
            }
        }
        if (selection.Active() != 0 &&
            RebelUI::Button(TR("Apply to Selected Object", "Aplicar al objeto seleccionado"),
                            {ImGui::GetContentRegionAvail().x, 26.0f}, RebelUI::Kind::Primary)) {
            AssignTextureToObject(selection.Active(), found->guid.empty() ? found->key : found->guid);
            Notify("Texture applied", ToastKind::Success, 2.0f);
        }
    } else if (found->kind == AssetKind::Mesh) {
        if (found->key != "builtin:cube") {
            try {
                int normals = assets.GetNormalsMode(found->key) == NormalsMode::Smooth ? 1 : 0;
                const char* items = Preferences().language == EditorLanguage::Spanish
                                        ? "Usar normales OBJ\0Recalcular suaves\0"
                                        : "Use OBJ normals\0Recalculate smooth\0";
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::Combo(TR("Normals", "Normales"), &normals, items)) {
                    assets.SetNormalsMode(found->key, normals == 1 ? NormalsMode::Smooth : NormalsMode::Preserve);
                }
            } catch (...) {
            }
        }
        if (RebelUI::Button(TR("Add to Scene", "Añadir a la escena"), {ImGui::GetContentRegionAvail().x, 26.0f},
                            RebelUI::Kind::Primary)) {
            AddMesh(found->key, {0, 0, 0});
        }
        DrawMeshImpostorInspector(found->key);
    } else if (found->kind == AssetKind::Script) {
        if (RebelUI::Button(TR("Open Script", "Abrir script"), {ImGui::GetContentRegionAvail().x, 26.0f},
                            RebelUI::Kind::Primary)) {
            OpenScript(found->key);
        }
        if (selection.Active() != 0 &&
            RebelUI::Button(TR("Attach to Selected Object", "Adjuntar al objeto seleccionado"),
                            {ImGui::GetContentRegionAvail().x, 26.0f}, RebelUI::Kind::Secondary)) {
            AttachScriptToObject(selection.Active(), found->key);
        }
    } else if (found->kind == AssetKind::Scene) {
        if (RebelUI::Button(TR("Open Scene", "Abrir escena"), {ImGui::GetContentRegionAvail().x, 26.0f},
                            RebelUI::Kind::Primary)) {
            OpenScene(assets.Path(found->key));
        }
    } else if (found->kind == AssetKind::Prefab) {
        if (RebelUI::Button(TR("Instantiate Prefab", "Instanciar prefab"), {ImGui::GetContentRegionAvail().x, 26.0f},
                            RebelUI::Kind::Primary)) {
            AddPrefab(found->key, {0, 0, 0});
        }
    } else if (found->kind == AssetKind::Audio) {
        try {
            const float duration = AudioEngine::ProbeDurationSeconds(assets.Path(found->key));
            ImGui::TextDisabled("%s: %.2f s", TR("Duration", "Duración"), duration);
        } catch (...) {
        }
        const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
        if (RebelUI::Button(TR("Preview Audio", "Escuchar"), {halfW, 26.0f}, RebelUI::Kind::Primary)) {
            audioEngine.PlayOneShot(found->guid.empty() ? found->key : found->guid, assets, 1.0f, 1.0f, AudioBus::SFX);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Stop All", "Detener"), {halfW, 26.0f}, RebelUI::Kind::Utility)) {
            audioEngine.StopAll();
        }
    }
}
