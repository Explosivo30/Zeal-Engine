#include "EngineAPI.h"
#include <string>



const char* GetEngineVersionString()
{
    // static keeps the string alive in memory after the function returns
    static const std::string version =
        std::to_string(Zeal::kEngineVersionMajor) + "." +
        std::to_string(Zeal::kEngineVersionMinor) + "." +
        std::to_string(Zeal::kEngineVersionPatch);
    return version.c_str();
}

int GetRuntimeApiVersion()
{
    return Zeal::kRuntimeApiVersion;
}

void SetLocalPosition(Transform& transform, const glm::vec3& position)
{
	transform.position = position;
}

void SetLocalRotation(Transform& transform, const glm::vec3& rotationDegrees)
{
	transform.rotation = rotationDegrees;
}

void SetLocalScale(Transform& transform, const glm::vec3& scale)
{
	transform.scale = scale;
}
