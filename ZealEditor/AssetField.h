#pragma once

#include "../EngineRuntimeZeal/ZealConstants.h"
#include "../EngineRuntimeZeal/Assets.h"

#include <GL/glew.h>

#include <functional>
#include <string>

// Unified drag-and-drop payload emitted by ProjectPanel and accepted by AssetField and Viewport
constexpr const char* kAssetDragPayloadType = "ZEAL_ASSET_GUID";

struct AssetDragPayload {
    AssetKind kind = AssetKind::Mesh;
    char guid[ZealConstants::Buffers::AssetField::GuidCapacity]{};
    char key[ZealConstants::Buffers::AssetField::KeyCapacity]{};
};

// Context callbacks connecting AssetField to AssetManager, thumbnails, and Project panel ping
struct AssetFieldContext {
    AssetManager* assets = nullptr;
    std::function<void(const std::string& keyOrGuid)> onPing;
    std::function<GLuint(const AssetEntry& entry)> getThumbnail;
};

struct AssetFieldOptions {
    bool allowAnyKind = false;
    bool allowClear = true;
    const char* emptyLabel = "(None)";
    // Optional comma-separated lowercase extensions such as ".glb,.gltf"
    const char* extensionFilter = nullptr;
    float previewSize = ZealConstants::Editor::AssetFieldOptions::DefaultPreviewSize;
};

// Draws a unified asset picker with thumbnail, typed drag & drop, ping-on-click, and searchable popup
bool DrawAssetField(const char* id,
                    AssetKind kind,
                    std::string& guidOrKey,
                    const AssetFieldContext& ctx,
                    const AssetFieldOptions& options = AssetFieldOptions{});

// Helper to test whether an asset entry passes kind and optional extension filters
bool AssetMatchesFilter(const AssetEntry& entry,
                        AssetKind kind,
                        bool allowAnyKind,
                        const char* extensionFilter);
