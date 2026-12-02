#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "httplib.h"

namespace agentlens {

using Json = nlohmann::json;

// Shared helpers for management API handlers.
namespace api {

inline void jsonOk(httplib::Response& res, const Json& body, int status = 200) {
    res.status = status;
    res.set_content(body.dump(), "application/json; charset=utf-8");
}

inline void jsonError(httplib::Response& res, int status, const std::string& message,
                      const std::string& type = "error") {
    Json e;
    e["error"] = {{"message", message}, {"type", type}, {"status", status}};
    res.status = status;
    res.set_content(e.dump(), "application/json; charset=utf-8");
}

inline Json bodyJson(const httplib::Request& req) {
    if (req.body.empty()) return Json::object();
    try {
        return Json::parse(req.body);
    } catch (...) {
        return Json::object();
    }
}

inline std::string queryStr(const httplib::Request& req, const std::string& key,
                            const std::string& def = "") {
    if (req.has_param(key)) return req.get_param_value(key);
    return def;
}

inline int queryInt(const httplib::Request& req, const std::string& key, int def = 0) {
    if (req.has_param(key)) {
        try { return std::stoi(req.get_param_value(key)); } catch (...) { return def; }
    }
    return def;
}

inline bool queryBool(const httplib::Request& req, const std::string& key, bool def = false) {
    if (!req.has_param(key)) return def;
    std::string v = req.get_param_value(key);
    return v == "1" || v == "true" || v == "yes";
}

// Extract a bearer token from Authorization header or X-AgentLens-Token.
inline std::string bearerToken(const httplib::Request& req) {
    std::string auth = req.get_header_value("Authorization");
    if (auth.rfind("Bearer ", 0) == 0) return auth.substr(7);
    std::string t = req.get_header_value("X-AgentLens-Token");
    if (!t.empty()) return t;
    return "";
}

inline std::string apiKeyFromRequest(const httplib::Request& req) {
    std::string auth = req.get_header_value("Authorization");
    if (auth.rfind("Bearer ", 0) == 0) return auth.substr(7);
    // Anthropic-style
    std::string xk = req.get_header_value("x-api-key");
    if (!xk.empty()) return xk;
    // Gemini-style
    std::string gk = req.get_header_value("x-goog-api-key");
    if (!gk.empty()) return gk;
    return "";
}

} // namespace api
} // namespace agentlens
