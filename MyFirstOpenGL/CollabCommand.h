#pragma once

#include <cstdint>
#include <string>
#include <optional>
#include "../EngineRuntimeZeal/Transform.h"
#include "Scene.h"

struct SetTransformCommand
{
	std::uint32_t objectId = 0;
	Transform localTransform;
};

bool ApplySetTransform(Scene& scene, const SetTransformCommand& command);

std::string TransformToJson(const SetTransformCommand& command);
std::optional<SetTransformCommand> TransformFromJson(const std::string& text);

