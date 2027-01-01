#pragma once

#include "EngineExport.h"
#include "Mesh.h"
#include "Transform.h"

#include <glm.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct GameObject;
class Scene;
class AssetManager;

enum class CsgOperation
{
    Add = 0,
    Subtract = 1,
    Intersect = 2
};

enum class CsgShape
{
    Box = 0,
    Wedge = 1,
    Stairs = 2,
    Prism = 3
};

enum class CsgCutDepthMode
{
    Through = 0,
    Manual = 1
};

enum class CsgBrushWarning
{
    None = 0,
    MissingTarget = 1,
    OrderedBeforeTarget = 2
};

struct CsgFaceMaterial
{
    std::string material;
    glm::vec2 uvScale{ 1.0f, 1.0f };
    glm::vec2 uvOffset{ 0.0f, 0.0f };
    float uvRotationDeg = 0.0f;

    bool operator==(const CsgFaceMaterial& o) const
    {
        return material == o.material &&
               uvScale == o.uvScale &&
               uvOffset == o.uvOffset &&
               uvRotationDeg == o.uvRotationDeg;
    }
    bool operator!=(const CsgFaceMaterial& o) const { return !(*this == o); }
};

struct CsgBrush
{
    uint64_t brushId = 0;
    std::string name = "Wall";
    CsgOperation op = CsgOperation::Add;
    CsgShape shape = CsgShape::Box;
    Transform localTransform;
    glm::vec3 size{ 4.0f, 3.0f, 0.3f };
    CsgCutDepthMode depthMode = CsgCutDepthMode::Through;
    float manualDepth = 0.15f;
    uint64_t targetBrushId = 0;
    int targetFaceIndex = -1; // 0:+X, 1:-X, 2:+Y, 3:-Y, 4:+Z, 5:-Z in target brush local space
    int stairSteps = 8;
    std::string defaultMaterial;
    std::unordered_map<int, CsgFaceMaterial> faceMaterials;

    bool operator==(const CsgBrush& o) const
    {
        return brushId == o.brushId &&
               name == o.name &&
               op == o.op &&
               shape == o.shape &&
               localTransform.position == o.localTransform.position &&
               localTransform.rotation == o.localTransform.rotation &&
               localTransform.scale == o.localTransform.scale &&
               size == o.size &&
               depthMode == o.depthMode &&
               manualDepth == o.manualDepth &&
               targetBrushId == o.targetBrushId &&
               targetFaceIndex == o.targetFaceIndex &&
               stairSteps == o.stairSteps &&
               defaultMaterial == o.defaultMaterial &&
               faceMaterials == o.faceMaterials;
    }

    bool operator!=(const CsgBrush& o) const { return !(*this == o); }
};

struct CsgGroupComponent
{
    uint64_t version = 1;
    uint64_t nextLocalBrushId = 1;
    std::vector<CsgBrush> operations;

    CsgBrush* FindBrush(uint64_t id)
    {
        for (CsgBrush& b : operations)
        {
            if (b.brushId == id)
                return &b;
        }
        return nullptr;
    }

    const CsgBrush* FindBrush(uint64_t id) const
    {
        for (const CsgBrush& b : operations)
        {
            if (b.brushId == id)
                return &b;
        }
        return nullptr;
    }

    uint64_t AllocateBrushId(uint32_t peerNamespace = 0)
    {
        const uint64_t nsPrefix = static_cast<uint64_t>(peerNamespace) << 32;
        uint64_t candidate = 0;
        do
        {
            if (nextLocalBrushId == 0)
                nextLocalBrushId = 1;
            candidate = nsPrefix | (nextLocalBrushId & 0xFFFFFFFFull);
            ++nextLocalBrushId;
        } while (candidate == 0 || FindBrush(candidate) != nullptr);
        return candidate;
    }

    bool operator==(const CsgGroupComponent& o) const
    {
        return version == o.version &&
               nextLocalBrushId == o.nextLocalBrushId &&
               operations == o.operations;
    }

    bool operator!=(const CsgGroupComponent& o) const { return !(*this == o); }
};

struct CsgTriangleOrigin
{
    uint64_t brushId = 0;
    int faceIndex = 0; // 0..5 for Box faces +X,-X,+Y,-Y,+Z,-Z
    bool isCutCap = false;
};

struct CsgBuildResult
{
    MeshAsset mesh;
    std::vector<CsgTriangleOrigin> triangleOrigins;
    std::unordered_map<uint64_t, CsgBrushWarning> warnings;
    std::unordered_map<uint64_t, float> resolvedDepths;
    std::vector<std::string> materialSlots;
};

ENGINE_API std::string CsgRuntimeMeshKey(uint32_t groupObjectId, bool playInstance = false);

ENGINE_API bool ComputeCsgBrushFaceFrame(
    const CsgBrush& brush,
    int faceIndex,
    glm::vec3& outCenterLocal,
    glm::vec3& outNormalLocal,
    glm::vec3& outTangentU,
    glm::vec3& outTangentV,
    float& outWidth,
    float& outHeight,
    float& outThickness);

ENGINE_API CsgBuildResult EvaluateCsgGroup(const CsgGroupComponent& group);

ENGINE_API CsgBuildResult RebuildCsgGroupMesh(GameObject& groupObject, AssetManager& assets, bool playInstance = false);

ENGINE_API void RebuildSceneCsgMeshes(Scene& scene, AssetManager& assets, bool playInstance = false);

ENGINE_API void UnregisterPlayCsgMeshes(const Scene& playScene, AssetManager& assets);

ENGINE_API bool RaycastCsgBuild(
    const CsgBuildResult& build,
    const glm::mat4& worldMatrix,
    const glm::vec3& rayOrigin,
    const glm::vec3& rayDir,
    float& outT,
    CsgTriangleOrigin& outOrigin,
    glm::vec3& outWorldNormal,
    glm::vec3& outWorldPoint);
