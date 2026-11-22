#include "EngineAPI.h"
int GetRuntimeApiVersion()
{
	return 2;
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
