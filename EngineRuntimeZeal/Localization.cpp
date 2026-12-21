#include "Localization.h"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace {

using Json = nlohmann::json;

LocalizationTable* g_activeLoc = nullptr;

std::string LowerAscii(std::string text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

std::string TrimWhitespace(const std::string& text) {
    std::size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }
    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(start, end - start);
}

void FlattenJsonEntries(const Json& node,
                        const std::string& prefix,
                        std::unordered_map<std::string, std::string>& outMap) {
    if (!node.is_object()) {
        return;
    }
    for (Json::const_iterator it = node.begin(); it != node.end(); ++it) {
        const std::string fullKey = prefix.empty() ? it.key() : (prefix + "." + it.key());
        if (it.value().is_string()) {
            outMap[fullKey] = it.value().get<std::string>();
        } else if (it.value().is_object()) {
            FlattenJsonEntries(it.value(), fullKey, outMap);
        }
    }
}

// Parses a single RFC-4180 CSV row from text starting at pos, advancing pos past the line ending
bool ReadCsvRow(const std::string& text, std::size_t& pos, std::vector<std::string>& outCells) {
    outCells.clear();
    if (pos >= text.size()) {
        return false;
    }

    // Skip UTF-8 BOM at the beginning of the file if present
    if (pos == 0 && text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        pos = 3;
    }

    while (pos < text.size()) {
        std::string cell;
        if (text[pos] == '"') {
            ++pos;
            while (pos < text.size()) {
                if (text[pos] == '"') {
                    if (pos + 1 < text.size() && text[pos + 1] == '"') {
                        cell.push_back('"');
                        pos += 2;
                    } else {
                        ++pos;
                        break;
                    }
                } else {
                    cell.push_back(text[pos]);
                    ++pos;
                }
            }
            while (pos < text.size() && text[pos] != ',' && text[pos] != '\n' && text[pos] != '\r') {
                ++pos;
            }
        } else {
            while (pos < text.size() && text[pos] != ',' && text[pos] != '\n' && text[pos] != '\r') {
                cell.push_back(text[pos]);
                ++pos;
            }
        }
        outCells.push_back(std::move(cell));

        if (pos < text.size() && text[pos] == ',') {
            ++pos;
            if (pos == text.size()) {
                outCells.push_back(std::string());
            }
            continue;
        }
        if (pos < text.size() && text[pos] == '\r') {
            ++pos;
        }
        if (pos < text.size() && text[pos] == '\n') {
            ++pos;
        }
        break;
    }
    return !outCells.empty();
}

} // namespace

std::string LocalizationTable::NormalizeLanguageCode(std::string code) {
    code = LowerAscii(TrimWhitespace(code));
    // Collapse regional tags like "es-ES" or "en_US" to base code if needed
    const std::size_t sep = code.find_first_of("-_");
    if (sep != std::string::npos) {
        code = code.substr(0, sep);
    }
    return code.empty() ? std::string("en") : code;
}

bool LocalizationTable::LoadJsonFile(const std::string& languageCode, const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadJsonString(languageCode, ss.str());
}

bool LocalizationTable::LoadJsonString(const std::string& languageCode, const std::string& jsonText) {
    try {
        const Json parsed = Json::parse(jsonText);
        if (!parsed.is_object()) {
            return false;
        }
        const std::string lang = NormalizeLanguageCode(languageCode);
        FlattenJsonEntries(parsed, std::string(), tables[lang]);
        return true;
    } catch (...) {
        return false;
    }
}

bool LocalizationTable::LoadCsvFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadCsvString(ss.str());
}

bool LocalizationTable::LoadCsvString(const std::string& csvText) {
    std::size_t pos = 0;
    std::vector<std::string> header;
    if (!ReadCsvRow(csvText, pos, header) || header.size() < 2) {
        return false;
    }

    std::vector<std::string> langCols;
    langCols.reserve(header.size() - 1);
    for (std::size_t c = 1; c < header.size(); ++c) {
        const std::string rawHeader = TrimWhitespace(header[c]);
        if (rawHeader.empty() || rawHeader[0] == '_' || rawHeader[0] == '-' || rawHeader[0] == '#') {
            langCols.emplace_back();
        } else {
            langCols.push_back(NormalizeLanguageCode(rawHeader));
        }
    }

    std::vector<std::string> row;
    bool loadedAny = false;
    while (ReadCsvRow(csvText, pos, row)) {
        if (row.empty()) {
            continue;
        }
        const std::string key = TrimWhitespace(row[0]);
        if (key.empty() || key[0] == '#') {
            continue;
        }
        for (std::size_t c = 1; c < row.size() && (c - 1) < langCols.size(); ++c) {
            if (!langCols[c - 1].empty() && !row[c].empty()) {
                tables[langCols[c - 1]][key] = row[c];
                loadedAny = true;
            }
        }
    }
    return loadedAny;
}

int LocalizationTable::LoadDirectory(const std::filesystem::path& directory) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return 0;
    }

    std::vector<std::filesystem::path> files;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.u8string() < b.u8string();
    });

    int filesLoaded = 0;
    for (const std::filesystem::path& path : files) {
        const std::string ext = LowerAscii(path.extension().u8string());
        if (ext == ".json") {
            const std::string lang = path.stem().u8string();
            if (LoadJsonFile(lang, path)) {
                ++filesLoaded;
            }
        } else if (ext == ".csv") {
            if (LoadCsvFile(path)) {
                ++filesLoaded;
            }
        }
    }
    return filesLoaded;
}

void LocalizationTable::SetEntry(const std::string& languageCode, const std::string& key, const std::string& value) {
    if (key.empty()) {
        return;
    }
    tables[NormalizeLanguageCode(languageCode)][key] = value;
}

void LocalizationTable::Clear() {
    tables.clear();
}

void LocalizationTable::SetLanguage(const std::string& languageCode) {
    activeLanguage = NormalizeLanguageCode(languageCode);
}

void LocalizationTable::SetFallbackLanguage(const std::string& languageCode) {
    fallbackLanguage = NormalizeLanguageCode(languageCode);
}

std::vector<std::string> LocalizationTable::AvailableLanguages() const {
    std::vector<std::string> langs;
    langs.reserve(tables.size());
    for (std::unordered_map<std::string, std::unordered_map<std::string, std::string>>::const_iterator it = tables.begin();
         it != tables.end(); ++it) {
        langs.push_back(it->first);
    }
    std::sort(langs.begin(), langs.end());
    return langs;
}

bool LocalizationTable::HasKey(const std::string& key) const {
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>::const_iterator activeIt =
        tables.find(activeLanguage);
    if (activeIt != tables.end() && activeIt->second.find(key) != activeIt->second.end()) {
        return true;
    }
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>::const_iterator fbIt =
        tables.find(fallbackLanguage);
    return fbIt != tables.end() && fbIt->second.find(key) != fbIt->second.end();
}

std::string LocalizationTable::Get(const std::string& key) const {
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>::const_iterator activeIt =
        tables.find(activeLanguage);
    if (activeIt != tables.end()) {
        const std::unordered_map<std::string, std::string>::const_iterator entry = activeIt->second.find(key);
        if (entry != activeIt->second.end()) {
            return entry->second;
        }
    }
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>::const_iterator fbIt =
        tables.find(fallbackLanguage);
    if (fbIt != tables.end()) {
        const std::unordered_map<std::string, std::string>::const_iterator entry = fbIt->second.find(key);
        if (entry != fbIt->second.end()) {
            return entry->second;
        }
    }
    return key;
}

std::string LocalizationTable::Format(const std::string& key, const std::vector<std::string>& args) const {
    const std::string text = Get(key);
    if (args.empty()) {
        return text;
    }

    // Single-pass substitution so an argument value containing "{1}" is never re-expanded.
    std::string out;
    out.reserve(text.size() + 32);
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '{') {
            const std::size_t close = text.find('}', i + 1);
            if (close != std::string::npos && close > i + 1) {
                bool allDigits = true;
                std::size_t idx = 0;
                for (std::size_t k = i + 1; k < close; ++k) {
                    if (!std::isdigit(static_cast<unsigned char>(text[k]))) {
                        allDigits = false;
                        break;
                    }
                    idx = idx * 10u + static_cast<std::size_t>(text[k] - '0');
                }
                if (allDigits && idx < args.size()) {
                    out += args[idx];
                    i = close + 1;
                    continue;
                }
            }
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

namespace Loc {

void Bind(LocalizationTable* table) {
    g_activeLoc = table;
}

void Unbind() {
    g_activeLoc = nullptr;
}

LocalizationTable* ActiveTable() {
    return g_activeLoc;
}

void SetLanguage(const std::string& languageCode) {
    if (g_activeLoc != nullptr) {
        g_activeLoc->SetLanguage(languageCode);
    }
}

std::string GetLanguage() {
    return (g_activeLoc != nullptr) ? g_activeLoc->GetLanguage() : std::string("en");
}

std::vector<std::string> AvailableLanguages() {
    return (g_activeLoc != nullptr) ? g_activeLoc->AvailableLanguages() : std::vector<std::string>{};
}

std::string Get(const std::string& key) {
    return (g_activeLoc != nullptr) ? g_activeLoc->Get(key) : key;
}

std::string Format(const std::string& key, std::initializer_list<std::string> args) {
    if (g_activeLoc == nullptr) {
        return key;
    }
    return g_activeLoc->Format(key, std::vector<std::string>(args.begin(), args.end()));
}

} // namespace Loc
