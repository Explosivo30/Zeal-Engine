#pragma once

#include <json.hpp>

struct GameObject;

// Encodes and decodes NavMesh components separately to keep Scene.cpp compact
void EncodeNavMeshComponents(const GameObject& object, nlohmann::json& data);
void DecodeNavMeshComponents(const nlohmann::json& data, GameObject& object);
