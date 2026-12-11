#include "ScriptFields.h"
#include <algorithm>

// Reads a stored value if the key exists and matches T
template <class T>
static bool TryReadField(const ScriptFieldMap* fields, const char* key, T& outValue)
{
    if (fields == nullptr || key == nullptr)
    {
        return false;
    }

    const ScriptFieldMap::const_iterator it = fields->find(key);
    if (it == fields->end() || !std::holds_alternative<T>(it->second))
    {
        return false;
    }

    outValue = std::get<T>(it->second);
    return true;
}

ScriptFieldApplier::ScriptFieldApplier(const ScriptFieldMap* fields)
    : fields(fields)
{
}

void ScriptFieldApplier::Int(const char* key, const char*, int& value)
{
    TryReadField<int>(fields, key, value);
}

void ScriptFieldApplier::Float(const char* key, const char*, float& value)
{
    TryReadField<float>(fields, key, value);
}

void ScriptFieldApplier::FloatRange(const char* key, const char*, float& value, float minValue, float maxValue)
{
    TryReadField<float>(fields, key, value);
    value = std::clamp(value, minValue, maxValue);
}

void ScriptFieldApplier::Bool(const char* key, const char*, bool& value)
{
    TryReadField<bool>(fields, key, value);
}

void ScriptFieldApplier::String(const char* key, const char*, std::string& value)
{
    TryReadField<std::string>(fields, key, value);
}

void ScriptFieldApplier::Vector2Field(const char* key, const char*, Vector2& value)
{
    TryReadField<Vector2>(fields, key, value);
}

void ScriptFieldApplier::Vector3Field(const char* key, const char*, Vector3& value)
{
    if (TryReadField<Vector3>(fields, key, value) || key == nullptr)
    {
        return;
    }

    // Fallback for old scenes that saved vectors as separate .x/.y/.z floats
    const std::string base(key);
    TryReadField<float>(fields, (base + ".x").c_str(), value.x);
    TryReadField<float>(fields, (base + ".y").c_str(), value.y);
    TryReadField<float>(fields, (base + ".z").c_str(), value.z);
}

void ScriptFieldApplier::ColorField(const char* key, const char*, Color& value)
{
    TryReadField<Color>(fields, key, value);
}

void ScriptFieldApplier::EnumField(const char* key, const char*, int& value, const char* const*, int optionCount)
{
    TryReadField<int>(fields, key, value);
    if (optionCount > 0)
    {
        value = std::clamp(value, 0, optionCount - 1);
    }
}

void ScriptFieldApplier::Object(const char* key, const char*, GameObjectReference& value)
{
    TryReadField<GameObjectReference>(fields, key, value);
}

void ScriptFieldApplier::Asset(const char* key, const char*, AssetReference& value)
{
    AssetReference stored;
    if (TryReadField<AssetReference>(fields, key, stored))
    {
        // Keep the script's AssetRefKind filter, only apply the saved key
        value.key = stored.key;
    }
}
