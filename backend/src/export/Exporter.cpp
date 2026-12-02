#include "agentlens/export/Exporter.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"

namespace agentlens {

Exporter& Exporter::instance() {
    static Exporter inst;
    return inst;
}

Json Exporter::resolveRequests(const Json& filters) {
    Json ids = Json::array();
    if (filters.contains("requestIds") && filters["requestIds"].is_array()) {
        for (const auto& id : filters["requestIds"]) if (id.is_string()) ids.push_back(id);
        return ids;
    }
    Json f = Json::object();
    auto put = [&](const char* k) {
        if (filters.contains(k) && filters[k].is_string() && !filters[k].get<std::string>().empty())
            f[k] = filters[k];
    };
    put("projectId"); put("model"); put("providerId"); put("state");
    put("from"); put("to"); put("query");
    f["limit"] = 500;
    f["offset"] = 0;
    int maxRequests = filters.value("limit", 1000);
    if (maxRequests > 5000) maxRequests = 5000;
    Json rows = Json::array();
    while (rows.size() < (size_t)maxRequests) {
        Json page = RequestStore::instance().listRequests(f);
        if (page.empty()) break;
        for (const auto& r : page) {
            if (rows.size() >= (size_t)maxRequests) break;
            rows.push_back(r);
            f["offset"] = f["offset"].get<int>() + 1;
        }
        if (page.size() < 500) break;
    }
    for (const auto& r : rows) ids.push_back(r.value("id", ""));
    return ids;
}

namespace {

Json maskedBody(const std::string& text, bool mask) {
    Json parsed;
    if (tryParseJson(text, parsed)) {
        if (!mask) return parsed;
        Json out = SensitiveFilter::instance().maskJson(parsed);
        return SensitiveFilter::instance().applyRules(out, "export");
    }
    if (!mask) return Json(text);
    return Json(SensitiveFilter::instance().applyRulesToText(
        SensitiveFilter::instance().maskText(text), "export"));
}

std::string bodyAsString(const Json& body) {
    if (body.is_string()) return body.get<std::string>();
    return body.dump();
}

Json headerArray(const Json& headers, bool mask) {
    Json out = Json::array();
    if (!headers.is_array() && !headers.is_object()) return out;
    if (headers.is_object()) {
        for (auto it = headers.begin(); it != headers.end(); ++it) {
            std::string name = it.key();
            std::string value = it.value().is_string() ? it.value().get<std::string>() : it.value().dump();
            if (mask) value = SensitiveFilter::instance().applyRulesToText(
                SensitiveFilter::instance().maskHeaderValue(name, value), "export");
            out.push_back({{"name", name}, {"value", value}});
        }
        return out;
    }
    for (const auto& h : headers) {
        if (!h.is_object()) continue;
        std::string name = h.value("name", "");
        std::string value = h.value("value", "");
        if (mask) value = SensitiveFilter::instance().applyRulesToText(
            SensitiveFilter::instance().maskHeaderValue(name, value), "export");
        out.push_back({{"name", name}, {"value", value}});
    }
    return out;
}

Json harHeaders(const Json& headers, bool mask) {
    return headerArray(headers, mask);
}

std::string harDate(const std::string& iso) {
    if (iso.size() >= 19) return iso.substr(0, 19) + "Z";
    return iso;
}

} // namespace

std::string Exporter::serialize(const Json& requestIds, const Json& opts) {
    std::string format = opts.value("format", "jsonl");
    bool mask = opts.value("masking", true);
    bool includeResponse = opts.value("includeResponse", true);
    std::string out;

    if (format == "jsonl") {
        for (const auto& id : requestIds) {
            std::string rid = id.get<std::string>();
            Json req = RequestStore::instance().getRequest(rid, true);
            if (req.is_null()) continue;
            Json line;
            line["type"] = "request";
            Json safeReq = req;
            safeReq["body"] = maskedBody(req.value("body", ""), mask);
            safeReq["headers"] = headerArray(req.value("headers", Json::array()), mask);
            line["request"] = safeReq;
            if (includeResponse) {
                Json resp = RequestStore::instance().getResponseForRequest(rid);
                if (!resp.is_null()) {
                    Json safeResp = resp;
                    safeResp["body"] = maskedBody(resp.value("body", ""), mask);
                    safeResp["headers"] = headerArray(resp.value("headers", Json::array()), mask);
                    line["response"] = safeResp;
                }
            }
            out += line.dump() + "\n";
        }
        return out;
    }

    // HAR 1.2
    Json entries = Json::array();
    for (const auto& id : requestIds) {
        std::string rid = id.get<std::string>();
        Json req = RequestStore::instance().getRequest(rid, true);
        if (req.is_null()) continue;
        std::string reqBody = bodyAsString(maskedBody(req.value("body", ""), mask));
        Json entry;
        entry["startedDateTime"] = harDate(req.value("createdAt", ""));
        entry["time"] = req.value("latencyMs", 0);
        entry["request"] = {
            {"method", req.value("method", "GET")},
            {"url", req.value("path", "")},
            {"httpVersion", "HTTP/1.1"},
            {"headers", harHeaders(req.value("headers", Json::array()), mask)},
            {"queryString", Json::array()},
            {"cookies", Json::array()},
            {"headersSize", -1},
            {"bodySize", req.value("bodySize", 0)},
            {"postData", {{"mimeType", "application/json"}, {"text", reqBody}}}
        };
        Json resp = RequestStore::instance().getResponseForRequest(rid);
        Json headers = Json::array();
        int status = 0;
        int64_t latency = 0;
        std::string respBody;
        if (!resp.is_null() && includeResponse) {
            headers = harHeaders(resp.value("headers", Json::array()), mask);
            status = resp.value("statusCode", 0);
            latency = resp.value("latencyMs", 0);
            respBody = bodyAsString(maskedBody(resp.value("body", ""), mask));
        }
        entry["response"] = {
            {"status", status},
            {"statusText", ""},
            {"httpVersion", "HTTP/1.1"},
            {"headers", headers},
            {"cookies", Json::array()},
            {"content", {{"size", (int64_t)respBody.size()}, {"mimeType", "application/json"}, {"text", respBody}}},
            {"redirectURL", ""},
            {"headersSize", -1},
            {"bodySize", (int64_t)respBody.size()}
        };
        entry["cache"] = Json::object();
        entry["timings"] = {{"send", 0}, {"wait", resp.value("ttftMs", 0)},
                            {"receive", latency - resp.value("ttftMs", 0)}, {"ssl", 0}};
        entries.push_back(entry);
    }
    Json har;
    har["log"] = {
        {"version", "1.2"},
        {"creator", {{"name", "AgentLens"}, {"version", "1.0"}}},
        {"pages", Json::array()},
        {"entries", entries}
    };
    return har.dump(2);
}

std::string Exporter::contentType(const std::string& format) {
    return format == "har" ? "application/json; charset=utf-8" : "application/x-ndjson; charset=utf-8";
}

std::string Exporter::fileExtension(const std::string& format) {
    return format == "har" ? "har" : "jsonl";
}

} // namespace agentlens
