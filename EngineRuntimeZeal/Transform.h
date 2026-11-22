#pragma once

#include <glm.hpp>
#include <optional>
#include "EngineExport.h"

constexpr float MinimumScale = 0.000001f;

struct Transform
{
	glm::vec3 position{ 0.0f };
	glm::vec3 rotation{ 0.0f };
	glm::vec3 scale{ 1.0f };

	ENGINE_API glm::mat4 Matrix() const;
	static ENGINE_API std::optional<Transform> FromMatrix(const glm::mat4& matrix);
	ENGINE_API void Rotate(float xDegrees, float yDegrees, float zDegrees);
};

