#pragma once

#include <json.hpp>

struct GameObject;

// Encodes and decodes GameObject UI components separately to keep Scene.cpp focused
void EncodeUIComponents(const GameObject& object, nlohmann::json& data);
void DecodeUIComponents(const nlohmann::json& data, GameObject& object);
