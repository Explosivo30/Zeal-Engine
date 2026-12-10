#pragma once

#include "Vector2.h"
#include "Vector3.h"

#include <cstdint>
#include <map>
#include <string>
#include <variant>

//Safe id handle gameobject in scene

struct GameObjectReference
{
	std::uint32_t id = 0;
};

//Color
struct Color
{
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float a = 1.0f;
};

//fILTER OF EDITER WHEN PICKING an asset for a script field

enum class AssetRefKind
{
	Any,
	Mesh,
	Texture,
	Prefab,
	Scene,
	Script
};

//Reference to a project asset identified by its asset key

struct AssetReference
{
	std::string key;
	AssetRefKind kind = AssetRefKind::Any;
};


//Unified value storage for any serialized script field
using ScriptFieldValue = std::variant<
	int,
	float,
	bool,
	std::string,
	Vector2,
	Vector3,
	Color,
	GameObjectReference,
	AssetReference
>;


//Field key -> stored value for a single script attached to a Gameobject
using ScriptFieldMap = std::map<std::string, ScriptFieldValue>;

//Interface used by scripts that use SerializeFields() to expose editable fields

class FieldVisual
{
public:
	//FieldVisual();
	virtual ~FieldVisual() = default;

	virtual void Int(const char*, const char*, int&) {}
	virtual void Float(const char* key, const char* label, float& value) = 0;
	virtual void FloatRange(const char*, const char*, float&, float, float) {}
	virtual void Bool(const char*, const char*, bool&) {}
	virtual void String(const char*, const char*, std::string&) {}
	virtual void Vector2Field(const char*, const char*, Vector2&) {}
	virtual void Vector3Field(const char*, const char*, Vector3&) {}
	virtual void ColorField(const char*, const char*, Color&) {}
	virtual void EnumField(const char*, const char*, int&, const char* const*, int) {}
	virtual void Object(const char*, const char*, GameObjectReference&) {}
	virtual void Asset(const char*, const char*, AssetReference&) {}

	//backwards compatible helper for existing scripts and assets calling fields vector
	void Vector(const std::string& key, const std::string& label, Vector3& value)
	{
		Vector3Field(key.c_str(), label.c_str(), value);
	}


};










