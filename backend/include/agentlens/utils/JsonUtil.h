#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Safe JSON parsing helpers
bool tryParseJson(const std::string& text, Json& out);
Json parseJsonOrNull(const std::string& text);
Json parseJsonOrDefault(const std::string& text, const Json& def);

// Path helpers on JSON
bool jsonGetPath(const Json& root, const std::string& dotPath, Json& out);
Json jsonValueAt(const Json& root, const std::string& dotPath);
bool jsonSetPath(Json& root, const std::string& dotPath, const Json& value);

// JSON structural diff
struct JsonDiffEntry {
    std::string path;
    std::string kind; // added | removed | changed | type_changed
    Json before;
    Json after;
};
std::vector<JsonDiffEntry> jsonDiff(const Json& a, const Json& b, const std::string& prefix = "");

std::string jsonTypeName(const Json& v);

} // namespace agentlens
