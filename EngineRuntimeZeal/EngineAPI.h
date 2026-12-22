#pragma once
#include "EngineExport.h"
#include "Transform.h"

namespace Zeal {

    // MAJOR MINOR PATCH
    inline constexpr int kEngineVersionMajor = 1;
    inline constexpr int kEngineVersionMinor = 2;
    inline constexpr int kEngineVersionPatch = 0;

    inline constexpr int kRuntimeApiVersion = 7;
}

ENGINE_API const char* GetEngineVersionString();
ENGINE_API int GetRuntimeApiVersion();

ENGINE_API void SetLocalPosition(Transform& transform, const glm::vec3& position);
ENGINE_API void SetLocalRotation(Transform& transform, const glm::vec3& rotationDegrees);
ENGINE_API void SetLocalScale(Transform& transform, const glm::vec3& scale);
