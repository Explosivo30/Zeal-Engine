#pragma once

#include "Vector2.h"
#include "Vector3.h"
#include "EngineExport.h"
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
	Script,
	Material,
	Audio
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

	virtual void Int(const char* key, const char* label, int& value) = 0;
	virtual void Float(const char* key, const char* label, float& value) = 0;
	virtual void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) = 0;
	virtual void Bool(const char* key, const char* label, bool& value) = 0;
	virtual void String(const char* key, const char* label, std::string& value) = 0;
	virtual void Vector2Field(const char* key, const char* label, Vector2& value) = 0;
	virtual void Vector3Field(const char* key, const char* label, Vector3& value) = 0;
	virtual void ColorField(const char* key, const char* label, Color& value) = 0;
	virtual void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) = 0;
	virtual void Object(const char* key, const char* label, GameObjectReference& value) = 0;
	virtual void Asset(const char* key, const char* label, AssetReference& value) = 0;

	// Optional UI grouping and bounded int slider (non-pure defaults preserve v1.x ABI compatibility)
	virtual void IntRange(const char* key, const char* label, int& value, int minValue, int maxValue)
	{
		Int(key, label, value);
		if (minValue <= maxValue)
		{
			if (value < minValue) value = minValue;
			if (value > maxValue) value = maxValue;
		}
	}
	virtual void Header(const char* title)
	{
		(void)title;
	}

	//backwards compatible helper for existing scripts and assets calling fields vector
	void Vector(const std::string& key, const std::string& label, Vector3& value)
	{
		Vector3Field(key.c_str(), label.c_str(), value);
	}

};


// Applies saved scriptFields onto a live Component instance
class ScriptFieldApplier final : public FieldVisual
{
public:
	ENGINE_API explicit ScriptFieldApplier(const ScriptFieldMap* fields);

	ENGINE_API void Int(const char* key, const char* label, int& value) override;
	ENGINE_API void Float(const char* key, const char* label, float& value) override;
	ENGINE_API void FloatRange(const char* key, const char* label, float& value, float minValue, float maxValue) override;
	ENGINE_API void Bool(const char* key, const char* label, bool& value) override;
	ENGINE_API void String(const char* key, const char* label, std::string& value) override;
	ENGINE_API void Vector2Field(const char* key, const char* label, Vector2& value) override;
	ENGINE_API void Vector3Field(const char* key, const char* label, Vector3& value) override;
	ENGINE_API void ColorField(const char* key, const char* label, Color& value) override;
	ENGINE_API void EnumField(const char* key, const char* label, int& value, const char* const* options, int optionCount) override;
	ENGINE_API void Object(const char* key, const char* label, GameObjectReference& value) override;
	ENGINE_API void Asset(const char* key, const char* label, AssetReference& value) override;

private:
	const ScriptFieldMap* fields = nullptr;
};










