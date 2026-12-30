#include "AssetOperations.h"
#include "../EngineRuntimeZeal/AssetRegistry.h"
#include "../EngineRuntimeZeal/Material.h"
#include "../EngineRuntimeZeal/Scene.h"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace AssetOperations {

namespace {

std::string LowerAscii(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

std::string SanitizeStem(const std::string& raw, const std::string& fallback) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_' || c == '-' || c == ' ') {
            out.push_back(c);
        }
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? fallback : out;
}

std::filesystem::path MakeUniquePath(const std::filesystem::path& dir,
                                     const std::string& stem,
                                     const std::string& ext) {
    std::filesystem::path candidate = dir / (stem + ext);
    int suffix = 1;
    while (std::filesystem::exists(candidate)) {
        candidate = dir / (stem + "_" + std::to_string(suffix++) + ext);
    }
    return candidate;
}

std::string ToRelKey(const std::filesystem::path& root, const std::filesystem::path& full) {
    return std::filesystem::relative(full, root).generic_string();
}

std::filesystem::path TargetSubfolderForExtension(const std::string& extLower) {
    if (extLower == ".obj" || extLower == ".gltf" || extLower == ".glb" || extLower == ".mtl") {
        return std::filesystem::path("Assets") / "Models";
    }
    if (extLower == ".png" || extLower == ".jpg" || extLower == ".jpeg" || extLower == ".tga" ||
        extLower == ".bmp" || extLower == ".ktx2") {
        return std::filesystem::path("Assets") / "Textures";
    }
    if (extLower == ".zealmat") {
        return std::filesystem::path("Assets") / "Materials";
    }
    if (extLower == ".prefab") {
        return std::filesystem::path("Assets") / "Prefabs";
    }
    if (extLower == ".zealscene") {
        return std::filesystem::path("Assets") / "Scenes";
    }
    if (extLower == ".cpp" || extLower == ".h" || extLower == ".hpp") {
        return std::filesystem::path("Scripts");
    }
    if (extLower == ".wav" || extLower == ".ogg" || extLower == ".mp3" || extLower == ".flac") {
        return std::filesystem::path("Assets") / "Audio";
    }
    return {};
}

bool MatchesTypeToken(AssetKind kind, const std::string& token) {
    if (token == "mesh" || token == "model" || token == "models") return kind == AssetKind::Mesh;
    if (token == "tex" || token == "texture" || token == "textures") return kind == AssetKind::Texture;
    if (token == "mat" || token == "material" || token == "materials") return kind == AssetKind::Material;
    if (token == "prefab" || token == "prefabs") return kind == AssetKind::Prefab;
    if (token == "scene" || token == "scenes") return kind == AssetKind::Scene;
    if (token == "script" || token == "scripts") return kind == AssetKind::Script;
    if (token == "audio" || token == "sound" || token == "sfx" || token == "music") return kind == AssetKind::Audio;
    return false;
}

std::string NormalizePathKey(const std::filesystem::path& p) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(p, ec);
    return LowerAscii((ec ? p.lexically_normal() : canonical).generic_string());
}

bool IsExternalGltfUri(const std::string& uri) {
    if (uri.empty()) return false;
    if (uri.rfind("data:", 0) == 0) return false;
    if (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0) return false;
    return true;
}

std::filesystem::path MakeUniqueSubdir(const std::filesystem::path& parentDir, const std::string& stem) {
    std::filesystem::path candidate = parentDir / stem;
    int suffix = 1;
    while (std::filesystem::exists(candidate)) {
        candidate = parentDir / (stem + "_" + std::to_string(suffix++));
    }
    return candidate;
}

} // namespace

ImportSummary ImportExternalFiles(const std::filesystem::path& projectRoot,
                                  const std::vector<std::filesystem::path>& sourcePaths) {
    ImportSummary summary;
    std::unordered_set<std::string> consumedPaths;

    // First pass: import .gltf files into dedicated Assets/Models/<stem>/ subfolders along with companion .bin/textures
    for (const std::filesystem::path& src : sourcePaths) {
        try {
            if (!std::filesystem::is_regular_file(src)) continue;
            const std::string extLower = LowerAscii(src.extension().string());
            if (extLower != ".gltf") continue;

            consumedPaths.insert(NormalizePathKey(src));
            const std::string cleanStem = SanitizeStem(src.stem().string(), "Model");
            const std::filesystem::path modelsRoot = projectRoot / "Assets" / "Models";
            std::filesystem::create_directories(modelsRoot);
            const std::filesystem::path targetDir = MakeUniqueSubdir(modelsRoot, cleanStem);
            std::filesystem::create_directories(targetDir);

            const std::filesystem::path dstGltf = targetDir / src.filename();
            std::filesystem::copy_file(src, dstGltf, std::filesystem::copy_options::overwrite_existing);

            std::vector<std::string> externalUris;
            std::unordered_set<std::string> seenUris;
            auto addUri = [&](const std::string& uri) {
                if (!IsExternalGltfUri(uri)) return;
                if (seenUris.insert(uri).second) {
                    externalUris.push_back(uri);
                }
            };

            try {
                std::ifstream in(src);
                if (in) {
                    const nlohmann::json j = nlohmann::json::parse(in);
                    if (j.contains("buffers") && j["buffers"].is_array()) {
                        for (const auto& buf : j["buffers"]) {
                            if (buf.is_object() && buf.contains("uri") && buf["uri"].is_string()) {
                                addUri(buf["uri"].get<std::string>());
                            }
                        }
                    }
                    if (j.contains("images") && j["images"].is_array()) {
                        for (const auto& img : j["images"]) {
                            if (img.is_object() && img.contains("uri") && img["uri"].is_string()) {
                                addUri(img["uri"].get<std::string>());
                            }
                        }
                    }
                }
            } catch (...) {
                // If JSON parsing fails, still check for sibling .bin below
            }

            const std::filesystem::path siblingBin = src.parent_path() / (src.stem().string() + ".bin");
            if (std::filesystem::is_regular_file(siblingBin)) {
                addUri(siblingBin.filename().string());
            }

            std::vector<std::string> missingUris;
            for (const std::string& uri : externalUris) {
                const std::filesystem::path relUri = std::filesystem::u8path(uri).lexically_normal();
                if (relUri.is_absolute() || (!relUri.empty() && *relUri.begin() == "..")) {
                    missingUris.push_back(uri);
                    continue;
                }
                std::filesystem::path resolvedSrc = src.parent_path() / relUri;
                if (!std::filesystem::is_regular_file(resolvedSrc)) {
                    resolvedSrc.clear();
                    const std::string wantedName = LowerAscii(relUri.filename().string());
                    for (const std::filesystem::path& candidate : sourcePaths) {
                        if (std::filesystem::is_regular_file(candidate) &&
                            LowerAscii(candidate.filename().string()) == wantedName) {
                            resolvedSrc = candidate;
                            break;
                        }
                    }
                }
                if (!resolvedSrc.empty() && std::filesystem::is_regular_file(resolvedSrc)) {
                    const std::filesystem::path dstDep = targetDir / relUri;
                    if (dstDep.has_parent_path()) {
                        std::filesystem::create_directories(dstDep.parent_path());
                    }
                    std::filesystem::copy_file(resolvedSrc, dstDep, std::filesystem::copy_options::overwrite_existing);
                    consumedPaths.insert(NormalizePathKey(resolvedSrc));
                } else {
                    missingUris.push_back(uri);
                }
            }

            if (!missingUris.empty()) {
                std::string missingList;
                for (std::size_t i = 0; i < missingUris.size(); ++i) {
                    if (i > 0) missingList += ", ";
                    missingList += missingUris[i];
                }
                summary.errors.push_back(
                    "[Warning] " + src.filename().string() +
                    ": faltan archivos externos (" + missingList +
                    "). Exporta como .glb autocontenido para evitar enlaces rotos.");
            }

            summary.importedRelPaths.push_back(ToRelKey(projectRoot, dstGltf));
            ++summary.importedCount;
        } catch (const std::exception& e) {
            summary.errors.push_back(src.filename().string() + ": " + e.what());
        }
    }

    // Second pass: import remaining files
    for (const std::filesystem::path& src : sourcePaths) {
        try {
            if (!std::filesystem::is_regular_file(src)) {
                ++summary.skippedCount;
                continue;
            }
            if (consumedPaths.count(NormalizePathKey(src)) > 0) {
                continue;
            }
            const std::string extLower = LowerAscii(src.extension().string());
            if (extLower == ".fbx") {
                ++summary.skippedCount;
                summary.errors.push_back(src.filename().string() + ": FBX no soportado: expórtalo como .glb desde Blender");
                continue;
            }
            if (extLower == ".hdr") {
                ++summary.skippedCount;
                summary.errors.push_back(src.filename().string() + ": HDR no soportado actualmente: usa texturas PNG/JPG/TGA/KTX2");
                continue;
            }
            const std::filesystem::path relDir = TargetSubfolderForExtension(extLower);
            if (relDir.empty()) {
                ++summary.skippedCount;
                continue;
            }
            const std::filesystem::path targetDir = projectRoot / relDir;
            std::filesystem::create_directories(targetDir);
            const std::filesystem::path dst = MakeUniquePath(targetDir, src.stem().string(), src.extension().string());
            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing);
            summary.importedRelPaths.push_back(ToRelKey(projectRoot, dst));
            ++summary.importedCount;
        } catch (const std::exception& e) {
            summary.errors.push_back(src.filename().string() + ": " + e.what());
        }
    }
    return summary;
}

bool RenameAssetPreservingGuid(const std::filesystem::path& projectRoot,
                               const std::string& oldKey,
                               const std::string& newStem,
                               std::string& outNewKey,
                               std::string& outError) {
    if (oldKey.empty() || oldKey.rfind("builtin:", 0) == 0) {
        outError = "Built-in assets cannot be renamed.";
        return false;
    }
    const std::filesystem::path oldPath = projectRoot / oldKey;
    if (!std::filesystem::is_regular_file(oldPath)) {
        outError = "Asset file not found on disk.";
        return false;
    }
    const std::string cleanStem = SanitizeStem(newStem, "");
    if (cleanStem.empty()) {
        outError = "Invalid asset name.";
        return false;
    }
    const std::filesystem::path newPath = oldPath.parent_path() / (cleanStem + oldPath.extension().string());
    if (newPath == oldPath) {
        outNewKey = oldKey;
        return true;
    }
    if (std::filesystem::exists(newPath)) {
        outError = "An asset with that name already exists.";
        return false;
    }
    try {
        std::filesystem::rename(oldPath, newPath);
        const std::filesystem::path oldMeta = AssetRegistry::MetaPathFor(oldPath);
        const std::filesystem::path newMeta = AssetRegistry::MetaPathFor(newPath);
        if (std::filesystem::is_regular_file(oldMeta)) {
            std::filesystem::rename(oldMeta, newMeta);
        }
        outNewKey = ToRelKey(projectRoot, newPath);
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

bool DuplicateAssetFile(const std::filesystem::path& projectRoot,
                        const std::string& key,
                        std::string& outNewKey,
                        std::string& outError) {
    if (key.empty() || key.rfind("builtin:", 0) == 0) {
        outError = "Built-in assets cannot be duplicated.";
        return false;
    }
    const std::filesystem::path src = projectRoot / key;
    if (!std::filesystem::is_regular_file(src)) {
        outError = "Asset file not found on disk.";
        return false;
    }
    try {
        const std::filesystem::path dst =
            MakeUniquePath(src.parent_path(), src.stem().string() + "_Copy", src.extension().string());
        std::filesystem::copy_file(src, dst);
        outNewKey = ToRelKey(projectRoot, dst);
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

bool DeleteAssetFile(const std::filesystem::path& projectRoot,
                     const std::string& key,
                     std::string& outError) {
    if (key.empty() || key.rfind("builtin:", 0) == 0) {
        outError = "Built-in assets cannot be deleted.";
        return false;
    }
    const std::filesystem::path target = projectRoot / key;
    if (!std::filesystem::exists(target)) {
        outError = "Asset file not found on disk.";
        return false;
    }
    try {
        std::filesystem::remove(target);
        const std::filesystem::path meta = AssetRegistry::MetaPathFor(target);
        if (std::filesystem::is_regular_file(meta)) {
            std::filesystem::remove(meta);
        }
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

bool CreateMaterialFile(const std::filesystem::path& projectRoot,
                        const std::string& baseName,
                        std::string& outRelKey,
                        std::string& outError) {
    try {
        const std::filesystem::path dir = projectRoot / "Assets" / "Materials";
        std::filesystem::create_directories(dir);
        const std::string clean = SanitizeStem(baseName, "NewMaterial");
        const std::filesystem::path dst = MakeUniquePath(dir, clean, ".zealmat");
        MaterialAsset mat;
        mat.name = dst.stem().string();
        mat.Save(dst);
        outRelKey = ToRelKey(projectRoot, dst);
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

Scene CreateStarterScene() {
    Scene s;
    s.lighting.background = {0.065f, 0.095f, 0.145f};
    s.lighting.ambientColor = {0.92f, 0.96f, 1.0f};
    s.lighting.ambientIntensity = 0.24f;

    GameObject sun;
    sun.name = "Directional Light";
    sun.mesh.clear();
    sun.light = LightComponent{};
    sun.light->type = LightType::Directional;
    sun.light->intensity = 1.35f;
    sun.transform.position = {0.0f, 6.0f, 0.0f};
    sun.transform.rotation = {-45.0f, 35.0f, 0.0f};
    s.Add(std::move(sun));

    GameObject cam;
    cam.name = "Main Camera";
    cam.tag = "MainCamera";
    cam.mesh.clear();
    cam.camera = CameraComponent{};
    cam.camera->main = true;
    cam.transform.position = {0.0f, 2.0f, 6.0f};
    s.Add(std::move(cam));

    GameObject floor;
    floor.name = "Ground";
    floor.mesh = "builtin:cube";
    floor.transform.position = {0.0f, -0.1f, 0.0f};
    floor.transform.scale = {16.0f, 0.2f, 16.0f};
    floor.color = {0.28f, 0.32f, 0.38f, 1.0f};
    floor.collider = ColliderComponent{};
    floor.collider->type = ColliderType::Box;
    s.Add(std::move(floor));

    return s;
}

bool CreateTemplateSceneFile(const std::filesystem::path& projectRoot,
                             const std::string& baseName,
                             std::string& outRelKey,
                             std::string& outError) {
    try {
        const std::filesystem::path dir = projectRoot / "Assets" / "Scenes";
        std::filesystem::create_directories(dir);
        const std::string clean = SanitizeStem(baseName, "NewScene");
        const std::filesystem::path dst = MakeUniquePath(dir, clean, ".zealscene");
        const Scene starter = CreateStarterScene();
        starter.Save(dst);
        outRelKey = ToRelKey(projectRoot, dst);
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

bool CreateAssetFolder(const std::filesystem::path& projectRoot,
                       const std::string& folderName,
                       std::string& outError) {
    const std::string clean = SanitizeStem(folderName, "");
    if (clean.empty()) {
        outError = "Invalid folder name.";
        return false;
    }
    try {
        const std::filesystem::path dst = projectRoot / "Assets" / clean;
        std::filesystem::create_directories(dst);
        return true;
    } catch (const std::exception& e) {
        outError = e.what();
        return false;
    }
}

bool MatchesAssetQuery(const AssetEntry& entry, const std::string& query) {
    if (query.empty()) {
        return true;
    }
    const std::string lowerLabel = LowerAscii(entry.label);
    const std::string lowerKey = LowerAscii(entry.key);

    std::istringstream iss(LowerAscii(query));
    std::string token;
    while (iss >> token) {
        if (token.rfind("t:", 0) == 0) {
            const std::string typeToken = token.substr(2);
            if (!typeToken.empty() && !MatchesTypeToken(entry.kind, typeToken)) {
                return false;
            }
        } else {
            if (lowerLabel.find(token) == std::string::npos && lowerKey.find(token) == std::string::npos) {
                return false;
            }
        }
    }
    return true;
}

} // namespace AssetOperations
