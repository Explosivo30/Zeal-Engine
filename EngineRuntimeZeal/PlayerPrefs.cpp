#include "PlayerPrefs.h"
#include "Platform.h"

#include <json.hpp>

#include <fstream>
#include <map>
#include <mutex>
#include <variant>

namespace {

using Json = nlohmann::json;
using PrefValue = std::variant<int, float, bool, std::string>;

std::mutex g_prefsMutex;
std::filesystem::path g_prefsPath;
std::map<std::string, PrefValue> g_prefs;
bool g_dirty = false;

bool LoadLocked() {
    g_prefs.clear();
    g_dirty = false;
    if (g_prefsPath.empty() || !std::filesystem::is_regular_file(g_prefsPath)) {
        return false;
    }
    std::ifstream in(g_prefsPath, std::ios::binary);
    if (!in) {
        return false;
    }
    try {
        Json parsed;
        in >> parsed;
        if (!parsed.is_object() || !parsed.contains("entries") || !parsed.at("entries").is_object()) {
            return false;
        }
        const Json& entries = parsed.at("entries");
        for (Json::const_iterator it = entries.begin(); it != entries.end(); ++it) {
            if (!it.value().is_object() || !it.value().contains("type") || !it.value().contains("value")) {
                continue;
            }
            const std::string type = it.value().value("type", std::string{});
            const Json& val = it.value().at("value");
            if (type == "int" && val.is_number_integer()) {
                g_prefs[it.key()] = val.get<int>();
            } else if (type == "float" && val.is_number()) {
                g_prefs[it.key()] = val.get<float>();
            } else if (type == "bool" && val.is_boolean()) {
                g_prefs[it.key()] = val.get<bool>();
            } else if (type == "string" && val.is_string()) {
                g_prefs[it.key()] = val.get<std::string>();
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool SaveLocked() {
    if (g_prefsPath.empty()) {
        return false;
    }
    Json entries = Json::object();
    for (std::map<std::string, PrefValue>::const_iterator it = g_prefs.begin(); it != g_prefs.end(); ++it) {
        if (std::holds_alternative<int>(it->second)) {
            entries[it->first] = Json{{"type", "int"}, {"value", std::get<int>(it->second)}};
        } else if (std::holds_alternative<float>(it->second)) {
            entries[it->first] = Json{{"type", "float"}, {"value", std::get<float>(it->second)}};
        } else if (std::holds_alternative<bool>(it->second)) {
            entries[it->first] = Json{{"type", "bool"}, {"value", std::get<bool>(it->second)}};
        } else if (std::holds_alternative<std::string>(it->second)) {
            entries[it->first] = Json{{"type", "string"}, {"value", std::get<std::string>(it->second)}};
        }
    }
    const Json payload = {
        {"format", "zeal-player-prefs"},
        {"version", 1},
        {"entries", entries}
    };
    try {
        Zeal::Platform::WriteFileAtomic(g_prefsPath, payload.dump(2));
        g_dirty = false;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

void PlayerPrefs::Bind(const std::filesystem::path& filePath) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    if (!g_prefsPath.empty() && g_prefsPath == filePath) {
        return;
    }
    if (g_dirty && !g_prefsPath.empty()) {
        SaveLocked();
    }
    g_prefsPath = filePath;
    LoadLocked();
}

void PlayerPrefs::Unbind() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    if (g_dirty && !g_prefsPath.empty()) {
        SaveLocked();
    }
    g_prefsPath.clear();
    g_prefs.clear();
    g_dirty = false;
}

std::filesystem::path PlayerPrefs::FilePath() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    return g_prefsPath;
}

void PlayerPrefs::SetInt(const std::string& key, int value) {
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    g_prefs[key] = value;
    g_dirty = true;
}

void PlayerPrefs::SetFloat(const std::string& key, float value) {
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    g_prefs[key] = value;
    g_dirty = true;
}

void PlayerPrefs::SetBool(const std::string& key, bool value) {
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    g_prefs[key] = value;
    g_dirty = true;
}

void PlayerPrefs::SetString(const std::string& key, const std::string& value) {
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    g_prefs[key] = value;
    g_dirty = true;
}

int PlayerPrefs::GetInt(const std::string& key, int defaultValue) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    const std::map<std::string, PrefValue>::const_iterator it = g_prefs.find(key);
    if (it == g_prefs.end()) return defaultValue;
    if (std::holds_alternative<int>(it->second)) return std::get<int>(it->second);
    if (std::holds_alternative<float>(it->second)) return static_cast<int>(std::get<float>(it->second));
    if (std::holds_alternative<bool>(it->second)) return std::get<bool>(it->second) ? 1 : 0;
    return defaultValue;
}

float PlayerPrefs::GetFloat(const std::string& key, float defaultValue) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    const std::map<std::string, PrefValue>::const_iterator it = g_prefs.find(key);
    if (it == g_prefs.end()) return defaultValue;
    if (std::holds_alternative<float>(it->second)) return std::get<float>(it->second);
    if (std::holds_alternative<int>(it->second)) return static_cast<float>(std::get<int>(it->second));
    return defaultValue;
}

bool PlayerPrefs::GetBool(const std::string& key, bool defaultValue) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    const std::map<std::string, PrefValue>::const_iterator it = g_prefs.find(key);
    if (it == g_prefs.end()) return defaultValue;
    if (std::holds_alternative<bool>(it->second)) return std::get<bool>(it->second);
    if (std::holds_alternative<int>(it->second)) return std::get<int>(it->second) != 0;
    return defaultValue;
}

std::string PlayerPrefs::GetString(const std::string& key, const std::string& defaultValue) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    const std::map<std::string, PrefValue>::const_iterator it = g_prefs.find(key);
    if (it != g_prefs.end() && std::holds_alternative<std::string>(it->second)) {
        return std::get<std::string>(it->second);
    }
    return defaultValue;
}

bool PlayerPrefs::HasKey(const std::string& key) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    return g_prefs.find(key) != g_prefs.end();
}

void PlayerPrefs::DeleteKey(const std::string& key) {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    if (g_prefs.erase(key) > 0) {
        g_dirty = true;
    }
}

void PlayerPrefs::DeleteAll() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    if (!g_prefs.empty()) {
        g_prefs.clear();
        g_dirty = true;
    }
}

std::vector<std::string> PlayerPrefs::Keys() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    std::vector<std::string> result;
    result.reserve(g_prefs.size());
    for (std::map<std::string, PrefValue>::const_iterator it = g_prefs.begin(); it != g_prefs.end(); ++it) {
        result.push_back(it->first);
    }
    return result;
}

bool PlayerPrefs::Save() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    return SaveLocked();
}

bool PlayerPrefs::Reload() {
    std::lock_guard<std::mutex> lock(g_prefsMutex);
    return LoadLocked();
}
