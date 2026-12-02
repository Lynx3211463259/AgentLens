#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"

namespace agentlens {

bool tryParseJson(const std::string& text, Json& out) {
    if (text.empty()) { out = Json(); return false; }
    try {
        out = Json::parse(text);
        return true;
    } catch (...) {
        return false;
    }
}

Json parseJsonOrNull(const std::string& text) {
    Json j;
    if (tryParseJson(text, j)) return j;
    return Json();
}

Json parseJsonOrDefault(const std::string& text, const Json& def) {
    Json j;
    if (tryParseJson(text, j)) return j;
    return def;
}

static std::vector<std::string> splitPath(const std::string& dotPath) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : dotPath) {
        if (c == '.') { parts.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

bool jsonGetPath(const Json& root, const std::string& dotPath, Json& out) {
    if (dotPath.empty()) { out = root; return true; }
    Json cur = root;
    for (const auto& p : splitPath(dotPath)) {
        if (cur.is_object()) {
            if (!cur.contains(p)) return false;
            cur = cur[p];
        } else if (cur.is_array()) {
            int idx = (int)toInt64(p, -1);
            if (idx < 0 || idx >= (int)cur.size()) return false;
            cur = cur[idx];
        } else {
            return false;
        }
    }
    out = cur;
    return true;
}

Json jsonValueAt(const Json& root, const std::string& dotPath) {
    Json out;
    if (jsonGetPath(root, dotPath, out)) return out;
    return Json();
}

bool jsonSetPath(Json& root, const std::string& dotPath, const Json& value) {
    auto parts = splitPath(dotPath);
    if (parts.empty()) { root = value; return true; }
    Json* cur = &root;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string& p = parts[i];
        if (cur->is_array()) {
            int idx = (int)toInt64(p, -1);
            if (idx < 0 || idx >= (int)cur->size()) return false;
            cur = &(*cur)[idx];
        } else {
            if (!cur->is_object()) *cur = Json::object();
            if (!cur->contains(p)) (*cur)[p] = Json::object();
            cur = &(*cur)[p];
        }
    }
    const std::string& last = parts.back();
    if (cur->is_array()) {
        int idx = (int)toInt64(last, -1);
        if (idx < 0 || idx >= (int)cur->size()) return false;
        (*cur)[idx] = value;
    } else {
        if (!cur->is_object()) *cur = Json::object();
        (*cur)[last] = value;
    }
    return true;
}

std::string jsonTypeName(const Json& v) {
    if (v.is_null()) return "null";
    if (v.is_boolean()) return "boolean";
    if (v.is_number_integer()) return "integer";
    if (v.is_number_float()) return "number";
    if (v.is_string()) return "string";
    if (v.is_array()) return "array";
    if (v.is_object()) return "object";
    return "unknown";
}

static void diffRec(const Json& a, const Json& b, const std::string& path,
                    std::vector<JsonDiffEntry>& out) {
    if (a.type() != b.type()) {
        out.push_back({path.empty() ? "/" : path, "type_changed", a, b});
        return;
    }
    if (a.is_object()) {
        for (auto it = a.begin(); it != a.end(); ++it) {
            std::string childPath = path + "/" + it.key();
            if (!b.contains(it.key())) {
                out.push_back({childPath, "removed", it.value(), Json()});
            } else {
                diffRec(it.value(), b[it.key()], childPath, out);
            }
        }
        for (auto it = b.begin(); it != b.end(); ++it) {
            if (!a.contains(it.key())) {
                out.push_back({path + "/" + it.key(), "added", Json(), it.value()});
            }
        }
    } else if (a.is_array()) {
        size_t n = std::min(a.size(), b.size());
        for (size_t i = 0; i < n; ++i) {
            diffRec(a[i], b[i], path + "/" + std::to_string(i), out);
        }
        for (size_t i = n; i < a.size(); ++i)
            out.push_back({path + "/" + std::to_string(i), "removed", a[i], Json()});
        for (size_t i = n; i < b.size(); ++i)
            out.push_back({path + "/" + std::to_string(i), "added", Json(), b[i]});
    } else {
        if (a != b) out.push_back({path.empty() ? "/" : path, "changed", a, b});
    }
}

std::vector<JsonDiffEntry> jsonDiff(const Json& a, const Json& b, const std::string& prefix) {
    std::vector<JsonDiffEntry> out;
    diffRec(a, b, prefix, out);
    return out;
}

} // namespace agentlens
