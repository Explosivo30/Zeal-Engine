#pragma once

#include <json.hpp>

struct GameObject;

// Encodes and decodes GameObject prefab link and override map separately from Scene.cpp
void EncodePrefabData(const GameObject& object, nlohmann::json& data);
void DecodePrefabData(const nlohmann::json& data, GameObject& object);
