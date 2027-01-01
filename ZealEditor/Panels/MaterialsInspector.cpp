#include "../../EngineRuntimeZeal/ZealConstants.h"
#include "../Editor.h"
#include "EditorPanelHelpers.h"
#include "../RebelUI.h"
#include "../../EngineRuntimeZeal/Platform.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

using namespace ZealEditorUtil;

namespace {

bool IsGltfPath(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".glb" || ext == ".gltf";
}

class ModifyMaterialAssetCommand final : public IEditCommand {
public:
    ModifyMaterialAssetCommand(Editor* editorPtr,
                               AssetManager* assetMgr,
                               std::string key,
                               MaterialAsset beforeMat,
                               MaterialAsset afterMat,
                               std::string actionLabel = "Edit Material")
        : editor(editorPtr),
          assets(assetMgr),
          matKey(std::move(key)),
          before(std::move(beforeMat)),
          after(std::move(afterMat)),
          label(std::move(actionLabel)) {}

    std::string Name() const override { return label; }
    void Execute(Scene&) override { Apply(after); }
    void Undo(Scene&) override { Apply(before); }

private:
    void Apply(const MaterialAsset& mat) const {
        if (!assets || matKey.empty()) return;
        try {
            mat.Save(assets->Path(matKey));
            assets->ReloadMaterial(matKey);
            if (editor) {
                editor->SendMaterialDeltaToCollab(matKey, mat);
            }
        } catch (...) {
        }
    }

    Editor* editor = nullptr;
    AssetManager* assets = nullptr;
    std::string matKey;
    MaterialAsset before;
    MaterialAsset after;
    std::string label;
};

struct MaterialUndoTracker {
    bool active = false;
    std::string matKey;
    MaterialAsset beforeState;
    MaterialAsset latestState;
};

MaterialUndoTracker s_matUndo;

struct SoundCueEditorCache {
    std::string key;
    SoundCueAsset cue;
    bool loaded = false;
};

SoundCueEditorCache s_cueCache;

struct SoundCueUndoTracker {
    bool active = false;
    std::string cueKey;
    SoundCueAsset beforeState;
    SoundCueAsset latestState;
};

SoundCueUndoTracker s_cueUndo;

class ModifySoundCueAssetCommand final : public IEditCommand {
public:
    ModifySoundCueAssetCommand(AssetManager* assetMgr,
                               std::string key,
                               SoundCueAsset beforeCue,
                               SoundCueAsset afterCue,
                               std::string actionLabel = "Edit Sound Cue")
        : assets(assetMgr),
          cueKey(std::move(key)),
          before(std::move(beforeCue)),
          after(std::move(afterCue)),
          label(std::move(actionLabel)) {}

    std::string Name() const override { return label; }
    void Execute(Scene&) override { Apply(after); }
    void Undo(Scene&) override { Apply(before); }

private:
    void Apply(const SoundCueAsset& c) const {
        if (!assets || cueKey.empty()) return;
        try {
            c.Save(assets->Path(cueKey));
            if (s_cueCache.key == cueKey) {
                s_cueCache.cue = c;
                s_cueCache.loaded = true;
            }
        } catch (...) {
        }
    }

    AssetManager* assets = nullptr;
    std::string cueKey;
    SoundCueAsset before;
    SoundCueAsset after;
    std::string label;
};

// Reusable live editor for any .zealmat MaterialAsset (shared by MaterialsInspector & Asset Inspector)
void DrawMaterialAssetProperties(Editor& editor,
                                 const std::string& matKey,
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
    const MaterialAsset beforeFrame = *loaded;
    MaterialAsset edited = beforeFrame;
    bool continuousChanged = false;
    bool discreteChanged = false;

    auto trackContinuous = [&](bool widgetChanged) {
        if (ImGui::IsItemActivated()) {
            s_matUndo.active = true;
            s_matUndo.matKey = matKey;
            s_matUndo.beforeState = beforeFrame;
            s_matUndo.latestState = edited;
        }
        if (widgetChanged) {
            continuousChanged = true;
            if (!s_matUndo.active || s_matUndo.matKey != matKey) {
                s_matUndo.active = true;
                s_matUndo.matKey = matKey;
                s_matUndo.beforeState = beforeFrame;
            }
            s_matUndo.latestState = edited;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (s_matUndo.active && s_matUndo.matKey == matKey) {
                if (!editor.IsPlaying()) {
                    editor.PushExecutedCommand(std::make_unique<ModifyMaterialAssetCommand>(
                        &editor, &assets, matKey, s_matUndo.beforeState, edited, "Edit Material " + edited.name));
                    editor.History().BreakMergeChain();
                }
                s_matUndo.active = false;
            }
        }
    };

    const char* shaders[] = {"StandardPBR", "StylizedToon", "Unlit", "Custom"};
    int shaderIdx = static_cast<int>(edited.shader);
    RebelUI::PropertyLabel(TR("Shader", "Shader"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##MatShader", &shaderIdx, shaders, 4)) {
        edited.shader = static_cast<MaterialShader>(shaderIdx);
        discreteChanged = true;
    }

    const char* queues[] = {"Opaque", "AlphaCutout", "Transparent"};
    int queueIdx = static_cast<int>(edited.queue);
    RebelUI::PropertyLabel(TR("Queue", "Cola"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##MatQueue", &queueIdx, queues, 3)) {
        edited.queue = static_cast<RenderQueue>(queueIdx);
        discreteChanged = true;
    }

    RebelUI::PropertyLabel(TR("Albedo", "Albedo"));
    trackContinuous(ImGui::ColorEdit4("##MatAlbedo", &edited.albedoColor.x, ImGuiColorEditFlags_NoInputs));

    const std::function<void(const char*, const char*, std::string&)> texField =
        [&](const char* label, const char* id, std::string& texKey) {
            RebelUI::PropertyLabel(label);
            AssetFieldOptions texOpts;
            texOpts.allowClear = true;
            texOpts.emptyLabel = "(None)";
            if (DrawAssetField(id, AssetKind::Texture, texKey, matCtx, texOpts)) {
                discreteChanged = true;
            }
        };

    texField("Albedo Map", "##MatAlbedoMap", edited.albedoMap);
    if (edited.shader != MaterialShader::Unlit) {
        texField("Normal Map", "##MatNormalMap", edited.normalMap);
        RebelUI::PropertyLabel(TR("Normal Scale", "Escala Normal"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatNormalScale", &edited.normalScale, 0.0f, 4.0f, "%.2f"));
    }
    if (edited.shader == MaterialShader::StandardPBR || edited.shader == MaterialShader::Custom) {
        texField("Metal/Rough", "##MatMRMap", edited.metallicRoughnessMap);
        texField("AO Map", "##MatAOMap", edited.aoMap);
        RebelUI::PropertyLabel(TR("AO Strength", "Fuerza AO"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatAoStrength", &edited.aoStrength, 0.0f, 2.0f, "%.2f"));
        RebelUI::PropertyLabel(TR("Metallic", "Metálico"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatMetallic", &edited.metallic, ZealConstants::MaterialAsset::MinMetallic, ZealConstants::MaterialAsset::MaxMetallic, "%.2f"));
        RebelUI::PropertyLabel(TR("Roughness", "Rugosidad"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatRoughness", &edited.roughness, ZealConstants::MaterialAsset::MinRoughness, ZealConstants::MaterialAsset::MaxRoughness, "%.2f"));
    }
    if (edited.shader == MaterialShader::StylizedToon) {
        RebelUI::PropertyLabel(TR("Toon Steps", "Bandas Toon"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderInt("##MatToonSteps", &edited.toonSteps, ZealConstants::MaterialAsset::MinToonSteps, ZealConstants::MaterialAsset::MaxToonSteps));
        RebelUI::PropertyLabel(TR("Smoothness", "Suavizado"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatToonSmooth", &edited.toonSmoothness, ZealConstants::MaterialAsset::MinToonSmoothness, ZealConstants::MaterialAsset::MaxToonSmoothness, "%.3f"));
        RebelUI::PropertyLabel(TR("Rim Color", "Color Borde"));
        trackContinuous(ImGui::ColorEdit3("##MatRimColor", &edited.rimColor.x, ImGuiColorEditFlags_NoInputs));
        RebelUI::PropertyLabel(TR("Rim Strength", "Fuerza Borde"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatRimStr", &edited.rimStrength, ZealConstants::MaterialAsset::MinRimStrength, ZealConstants::MaterialAsset::MaxRimStrength, "%.2f"));
    }
    if (edited.shader == MaterialShader::Custom) {
        char fragBuf[ZealConstants::Buffers::MaterialsInspector::FragBufCapacity]{};
        Zeal::Platform::CopyString(fragBuf, edited.customFragmentShader);
        RebelUI::PropertyLabel("Frag Shader");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##MatCustomFrag", fragBuf, sizeof(fragBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
            edited.customFragmentShader = fragBuf;
            discreteChanged = true;
        }
        char vertBuf[ZealConstants::Buffers::MaterialsInspector::VertBufCapacity]{};
        Zeal::Platform::CopyString(vertBuf, edited.customVertexShader);
        RebelUI::PropertyLabel("Vert Shader");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##MatCustomVert", vertBuf, sizeof(vertBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
            edited.customVertexShader = vertBuf;
            discreteChanged = true;
        }
    }

    texField("Emissive Map", "##MatEmissiveMap", edited.emissiveMap);
    RebelUI::PropertyLabel(TR("Emissive", "Emisivo"));
    trackContinuous(ImGui::ColorEdit3("##MatEmissive", &edited.emissiveColor.x, ImGuiColorEditFlags_NoInputs));
    RebelUI::PropertyLabel(TR("Emissive Int.", "Int. Emisiva"));
    ImGui::SetNextItemWidth(-1.0f);
    trackContinuous(ImGui::DragFloat("##MatEmissiveInt", &edited.emissiveIntensity, ZealConstants::Editor::MaterialsInspector::StepMatEmissiveInt, ZealConstants::Editor::MaterialsInspector::MinMatEmissiveInt, ZealConstants::Editor::MaterialsInspector::MaxMatEmissiveInt, "%.2f"));

    RebelUI::PropertyLabel(TR("UV Tiling", "Repetición UV"));
    ImGui::SetNextItemWidth(-1.0f);
    trackContinuous(ImGui::DragFloat2("##MatUvTiling", &edited.uvTiling.x, 0.05f, -100.0f, 100.0f, "%.2f"));

    RebelUI::PropertyLabel(TR("UV Offset", "Desfase UV"));
    ImGui::SetNextItemWidth(-1.0f);
    trackContinuous(ImGui::DragFloat2("##MatUvOffset", &edited.uvOffset.x, 0.02f, -100.0f, 100.0f, "%.2f"));

    if (edited.queue == RenderQueue::AlphaCutout) {
        RebelUI::PropertyLabel(TR("Alpha Cutoff", "Corte Alfa"));
        ImGui::SetNextItemWidth(-1.0f);
        trackContinuous(ImGui::SliderFloat("##MatCutoff", &edited.alphaCutoff, ZealConstants::MaterialAsset::MinAlphaCutoff, ZealConstants::MaterialAsset::MaxAlphaCutoff, "%.2f"));
    }
    RebelUI::PropertyLabel(TR("Double Sided", "Doble cara"));
    if (RebelUI::ToggleSwitch("##MatDouble", &edited.doubleSided)) {
        discreteChanged = true;
    }

    if (continuousChanged || discreteChanged) {
        try {
            edited.Save(assets.Path(matKey));
            assets.ReloadMaterial(matKey);
            editor.SendMaterialDeltaToCollab(matKey, edited);
            if (discreteChanged && !editor.IsPlaying()) {
                editor.PushExecutedCommand(std::make_unique<ModifyMaterialAssetCommand>(
                    &editor, &assets, matKey, beforeFrame, edited, "Edit Material " + edited.name));
                editor.History().BreakMergeChain();
            }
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
    std::string gltfSourceKey;
    if (object.skinnedMesh && !object.skinnedMesh->modelAsset.empty()) {
        gltfSourceKey = object.skinnedMesh->modelAsset;
    } else if (!object.mesh.empty() && object.mesh.rfind("builtin:", 0) != 0) {
        try {
            if (IsGltfPath(assets.Path(object.mesh))) {
                gltfSourceKey = object.mesh;
            }
        } catch (...) {
        }
    }
    const SkinnedModelAsset* skinnedAsset =
        !gltfSourceKey.empty() ? assets.GetSkinnedAsset(gltfSourceKey) : nullptr;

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

    if (!gltfSourceKey.empty() && skinnedAsset) {
        if (RebelUI::Button(TR("Extract .zealmat Materials from glTF", "Extraer materiales .zealmat de glTF"),
                            {ImGui::GetContentRegionAvail().x, 24.0f}, RebelUI::Kind::Primary)) {
            try {
                const std::string beforeJson = !playing ? Scene::EncodeObjectJson(object) : std::string();
                const std::filesystem::path gltfFullPath = assets.Path(gltfSourceKey);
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
                    if (!playing) {
                        const std::string afterJson = Scene::EncodeObjectJson(object);
                        if (afterJson != beforeJson) {
                            std::vector<ModifyObjectsCommand::ObjectDelta> deltas;
                            deltas.push_back({object.id, beforeJson, afterJson});
                            PushExecutedCommand(std::make_unique<ModifyObjectsCommand>(
                                "Extract glTF Materials", std::move(deltas), 0ULL));
                            history.BreakMergeChain();
                            SendObjectToCollab(object.id);
                        }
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
            if (playing) {
                object.materials[slot] = editedMat;
            } else {
                AssignMaterialToObject(object.id, slot, editedMat);
            }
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
                const std::string token = guid.empty() ? relPath : guid;
                if (playing) {
                    object.materials[slot] = token;
                } else {
                    AssignMaterialToObject(object.id, slot, token);
                }
                Log("Created material: " + relPath);
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }

        DrawMaterialAssetProperties(*this, object.materials[slot], assets, matCtx,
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
        DrawMaterialAssetProperties(*this, found->key, assets, matCtx, [this](const std::string& msg) { Log(msg); });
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
        if (found->key.rfind("builtin:", 0) != 0) {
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
    } else if (found->kind == AssetKind::SoundCue) {
        if (!s_cueCache.loaded || s_cueCache.key != found->key) {
            try {
                s_cueCache.cue = SoundCueAsset::Load(assets.Path(found->key));
                s_cueCache.key = found->key;
                s_cueCache.loaded = true;
            } catch (const std::exception& e) {
                ImGui::TextWrapped("%s", e.what());
                return;
            }
        }

        const SoundCueAsset beforeFrame = s_cueCache.cue;
        SoundCueAsset& cue = s_cueCache.cue;
        bool continuousChanged = false;
        bool discreteChanged = false;

        auto trackCueContinuous = [&](bool widgetChanged) {
            if (ImGui::IsItemActivated()) {
                s_cueUndo.active = true;
                s_cueUndo.cueKey = found->key;
                s_cueUndo.beforeState = beforeFrame;
                s_cueUndo.latestState = cue;
            }
            if (widgetChanged) {
                continuousChanged = true;
                if (!s_cueUndo.active || s_cueUndo.cueKey != found->key) {
                    s_cueUndo.active = true;
                    s_cueUndo.cueKey = found->key;
                    s_cueUndo.beforeState = beforeFrame;
                }
                s_cueUndo.latestState = cue;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                if (s_cueUndo.active && s_cueUndo.cueKey == found->key) {
                    if (!playing) {
                        PushExecutedCommand(std::make_unique<ModifySoundCueAssetCommand>(
                            &assets, found->key, s_cueUndo.beforeState, cue, "Edit Sound Cue " + found->label));
                        history.BreakMergeChain();
                    }
                    s_cueUndo.active = false;
                }
            }
        };

        if (ImGui::BeginTable("##SoundCueProps", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 112.0f);
            ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

            static const char* kBuses[] = {"Master", "SFX", "Music", "Voice"};
            int busIdx = std::clamp(static_cast<int>(cue.bus), 0, 3);
            RebelUI::PropertyLabel(TR("Audio Bus", "Bus de Audio"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##CueBus", &busIdx, kBuses, 4)) {
                cue.bus = static_cast<AudioBus>(busIdx);
                discreteChanged = true;
            }

            char groupBuf[128]{};
            Zeal::Platform::CopyString(groupBuf, cue.mixerGroup);
            RebelUI::PropertyLabel(TR("Mixer Group", "Grupo Mixer"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##CueMixerGroup", groupBuf, sizeof(groupBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                cue.mixerGroup = groupBuf;
                discreteChanged = true;
            }

            RebelUI::PropertyLabel(TR("Priority", "Prioridad"));
            ImGui::SetNextItemWidth(-1.0f);
            trackCueContinuous(ImGui::SliderInt("##CuePriority", &cue.priority, 0, 255));

            RebelUI::PropertyLabel(TR("Volume Min", "Volumen Mín"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##CueVolMin", &cue.volumeMin, 0.0f, 2.0f, "%.2f")) {
                if (cue.volumeMin > cue.volumeMax) cue.volumeMax = cue.volumeMin;
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            RebelUI::PropertyLabel(TR("Volume Max", "Volumen Máx"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##CueVolMax", &cue.volumeMax, 0.0f, 2.0f, "%.2f")) {
                if (cue.volumeMax < cue.volumeMin) cue.volumeMin = cue.volumeMax;
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            RebelUI::PropertyLabel(TR("Pitch Min", "Tono Mín"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##CuePitchMin", &cue.pitchMin, 0.25f, 3.0f, "%.2f")) {
                if (cue.pitchMin > cue.pitchMax) cue.pitchMax = cue.pitchMin;
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            RebelUI::PropertyLabel(TR("Pitch Max", "Tono Máx"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::SliderFloat("##CuePitchMax", &cue.pitchMax, 0.25f, 3.0f, "%.2f")) {
                if (cue.pitchMax < cue.pitchMin) cue.pitchMin = cue.pitchMax;
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            RebelUI::PropertyLabel(TR("No Repeat Last", "Sin Repetir"));
            if (RebelUI::ToggleSwitch("##CueNoRepeat", &cue.noRepeatLast)) {
                discreteChanged = true;
            }

            RebelUI::PropertyLabel(TR("Cooldown (s)", "Enfriamiento (s)"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragFloat("##CueCooldown", &cue.cooldownSeconds, 0.02f, 0.0f, 60.0f, "%.2f s")) {
                cue.cooldownSeconds = std::max(0.0f, cue.cooldownSeconds);
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            int maxConc = std::max(1, static_cast<int>(cue.maxConcurrent));
            RebelUI::PropertyLabel(TR("Max Concurrent", "Máx Simultáneos"));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::DragInt("##CueMaxConc", &maxConc, 0.2f, 1, 64)) {
                cue.maxConcurrent = static_cast<std::uint32_t>(std::max(1, maxConc));
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }

            ImGui::EndTable();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextDisabled("%s (%zu)", TR("Clips", "Clips"), cue.entries.size());

        const AssetFieldContext audioCtx = MakeAssetFieldContext();
        int removeIdx = -1;
        for (int i = 0; i < static_cast<int>(cue.entries.size()); ++i) {
            ImGui::PushID(i);
            SoundCueEntry& entry = cue.entries[static_cast<std::size_t>(i)];

            AssetFieldOptions clipOpts;
            clipOpts.allowClear = true;
            clipOpts.emptyLabel = TR("(Select Audio Clip)", "(Seleccionar clip)");
            if (DrawAssetField("##CueClipField", AssetKind::Audio, entry.clip, audioCtx, clipOpts)) {
                discreteChanged = true;
            }

            const float w = std::max(80.0f, ImGui::GetContentRegionAvail().x - 32.0f);
            ImGui::SetNextItemWidth(w);
            if (ImGui::SliderFloat("##CueWeight", &entry.weight, 0.01f, 10.0f, "Weight: %.2f")) {
                entry.weight = std::max(0.01f, entry.weight);
                trackCueContinuous(true);
            } else {
                trackCueContinuous(false);
            }
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::SmallButton("X##CueDel")) {
                removeIdx = i;
            }
            ImGui::Spacing();
            ImGui::PopID();
        }

        if (removeIdx >= 0 && static_cast<std::size_t>(removeIdx) < cue.entries.size()) {
            cue.entries.erase(cue.entries.begin() + removeIdx);
            discreteChanged = true;
        }

        if (RebelUI::Button(TR("+ Add Clip", "+ Añadir Clip"), {ImGui::GetContentRegionAvail().x, 24.0f},
                            RebelUI::Kind::Secondary)) {
            cue.entries.push_back(SoundCueEntry{"", 1.0f});
            discreteChanged = true;
        }

        if (continuousChanged || discreteChanged) {
            try {
                cue.Save(assets.Path(found->key));
                if (discreteChanged && !playing) {
                    PushExecutedCommand(std::make_unique<ModifySoundCueAssetCommand>(
                        &assets, found->key, beforeFrame, cue, "Edit Sound Cue " + found->label));
                    history.BreakMergeChain();
                }
            } catch (const std::exception& e) {
                Log(e.what());
            }
        }

        ImGui::Spacing();
        const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
        if (RebelUI::Button(TR("Play Preview", "Reproducir"), {halfW, 26.0f}, RebelUI::Kind::Primary)) {
            audioEngine.PlayCue(cue, found->key, assets);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (RebelUI::Button(TR("Stop All", "Detener"), {halfW, 26.0f}, RebelUI::Kind::Utility)) {
            audioEngine.StopAll();
        }
    }
}
