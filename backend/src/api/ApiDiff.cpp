#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/replay/ReplayManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TextDiff.h"

namespace agentlens {
namespace api {

namespace {

struct Side {
    std::string label;
    std::string body;
    Json meta = Json::object();
    Json usage = Json::object();
};

std::vector<std::string> ignorePathList(const Json& b) {
    std::vector<std::string> out;
    Json paths = b.value("ignorePaths", Json::array());
    if (paths.is_string()) paths = Json::array({paths});
    if (paths.is_array()) {
        for (const auto& p : paths) if (p.is_string() && !p.get<std::string>().empty())
            out.push_back(p.get<std::string>());
    }
    return out;
}

Json stripIgnored(const Json& in, const std::vector<std::string>& paths) {
    Json out = in;
    for (const auto& path : paths) {
        Json* cur = &out;
        std::string part;
        std::vector<std::string> parts;
        for (char c : path) {
            if (c == '.') { parts.push_back(part); part.clear(); }
            else part.push_back(c);
        }
        parts.push_back(part);
        bool valid = true;
        for (size_t i = 0; i + 1 < parts.size(); ++i) {
            if (cur->is_object()) {
                if (!cur->contains(parts[i])) { valid = false; break; }
                cur = &(*cur)[parts[i]];
            } else if (cur->is_array()) {
                int idx = -1;
                try { idx = std::stoi(parts[i]); } catch (...) {}
                if (idx < 0 || idx >= (int)cur->size()) { valid = false; break; }
                cur = &(*cur)[idx];
            } else { valid = false; break; }
        }
        if (!valid) continue;
        const std::string& last = parts.back();
        if (cur->is_object()) cur->erase(last);
        else if (cur->is_array()) {
            int idx = -1;
            try { idx = std::stoi(last); } catch (...) {}
            if (idx >= 0 && idx < (int)cur->size()) cur->erase(idx);
        }
    }
    return out;
}

Json jsonEntries(const std::vector<JsonDiffEntry>& entries) {
    Json out = Json::array();
    for (const auto& e : entries) {
        out.push_back({{"path", e.path}, {"kind", e.kind}, {"before", e.before}, {"after", e.after}});
    }
    return out;
}

bool resolveSide(const Json& spec, Side& side, std::string& err) {
    if (!spec.is_object()) { err = "each side must be an object"; return false; }

    std::string requestId = spec.value("requestId", "");
    int versionNo = spec.value("versionNo", 0);
    std::string kind = spec.value("kind", "request");
    if (!requestId.empty()) {
        Json req = RequestStore::instance().getRequest(requestId, true);
        if (req.is_null()) { err = "request not found: " + requestId; return false; }
        side.meta["requestId"] = requestId;
        side.meta["model"] = req.value("model", "");
        side.meta["path"] = req.value("path", "");
        side.meta["createdAt"] = req.value("createdAt", "");
        side.meta["state"] = req.value("state", "");
        if (kind == "response") {
            Json resp = RequestStore::instance().getResponseForRequest(requestId);
            if (resp.is_null()) { err = "response not found for request: " + requestId; return false; }
            side.body = resp.value("body", "");
            side.meta["responseId"] = resp.value("id", "");
            side.meta["statusCode"] = resp.value("statusCode", 0);
            side.meta["finishReason"] = resp.value("finishReason", "");
            side.meta["latencyMs"] = resp.value("latencyMs", 0);
            side.meta["ttftMs"] = resp.value("ttftMs", 0);
            side.meta["model"] = resp.value("model", req.value("model", ""));
            side.usage = resp.value("usage", Json::object());
            std::string respId = resp.value("id", "");
            if (versionNo > 0) {
                auto versions = RequestStore::instance().listResponseVersions(respId);
                for (const auto& v : versions) {
                    if (v.value("versionNo", 0) == versionNo) {
                        side.body = v.value("body", "");
                        side.meta["responseVersion"] = versionNo;
                        break;
                    }
                }
            }
        } else {
            side.body = req.value("body", "");
            if (versionNo > 0) {
                auto versions = RequestStore::instance().listRequestVersions(requestId);
                for (const auto& v : versions) {
                    if (v.value("versionNo", 0) == versionNo) {
                        side.body = v.value("body", "");
                        side.meta["requestVersion"] = versionNo;
                        break;
                    }
                }
            }
            side.meta["kind"] = "request";
        }
        return true;
    }
    if (!spec.contains("body")) { err = "side needs requestId or body"; return false; }
    side.body = spec.value("body", "");
    side.label = spec.value("label", "");
    side.meta["kind"] = "inline";
    side.meta["label"] = side.label;
    return true;
}

Json usageDelta(const Json& a, const Json& b) {
    Json out = Json::object();
    auto pick = [&](const Json& u, const char* key) -> int {
        if (!u.is_object()) return 0;
        if (u.contains(key) && u[key].is_number()) return u[key].get<int>();
        if (std::string(key) == "inputTokens") return u.value("prompt_tokens", 0);
        if (std::string(key) == "outputTokens") return u.value("completion_tokens", 0);
        if (std::string(key) == "totalTokens") return u.value("total_tokens", 0);
        return 0;
    };
    const char* keys[] = {"promptTokens", "completionTokens", "totalTokens", "cacheTokens", "reasoningTokens"};
    for (const char* k : keys) {
        int av = pick(a, k), bv = pick(b, k);
        out[k] = {{"left", av}, {"right", bv}, {"delta", bv - av}};
    }
    return out;
}

} // namespace

void registerDiffRoutes(httplib::Server& svr) {
    svr.Post("/api/v1/diff", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.contains("left") || !b.contains("right")) {
            jsonError(res, 400, "left and right are required", "invalid_argument");
            return;
        }
        Side left, right;
        std::string err;
        if (!resolveSide(b["left"], left, err) || !resolveSide(b["right"], right, err)) {
            jsonError(res, 404, err, "not_found");
            return;
        }

        Json leftJson = parseJsonOrNull(left.body);
        Json rightJson = parseJsonOrNull(right.body);
        bool structural = !leftJson.is_null() && !rightJson.is_null();
        std::vector<JsonDiffEntry> entries;
        if (structural) {
            auto paths = ignorePathList(b);
            if (!paths.empty()) {
                leftJson = stripIgnored(leftJson, paths);
                rightJson = stripIgnored(rightJson, paths);
            }
            entries = jsonDiff(leftJson, rightJson);
        }

        Json out;
        out["text"] = textDiff(left.body, right.body);
        out["structural"] = structural;
        out["json"] = jsonEntries(entries);
        out["changeCount"] = (int)entries.size();
        out["responseDiff"] = (!left.usage.is_null() || !right.usage.is_null())
                                  ? ReplayManager::diffResponses(left.body, right.body)
                                  : Json::object();
        out["usage"] = usageDelta(left.usage, right.usage);
        out["left"] = left.meta;
        out["right"] = right.meta;
        jsonOk(res, out);
    });
}

} // namespace api
} // namespace agentlens
