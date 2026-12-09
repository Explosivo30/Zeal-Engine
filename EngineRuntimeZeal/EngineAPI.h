#pragma once
#include "EngineExport.h"
#include "Transform.h"

namespace Zeal {
inline constexpr int kRuntimeApiVersion = 4;
}

ENGINE_API int GetRuntimeApiVersion();

ENGINE_API void SetLocalPosition(Transform& transform, const glm::vec3& position);
ENGINE_API void SetLocalRotation(Transform& transform, const glm::vec3& rotationDegrees);
ENGINE_API void SetLocalScale(Transform& transform, const glm::vec3& scale);
