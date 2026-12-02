#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"

#include <map>

namespace agentlens {
namespace api {

static std::string rangeToIso(const std::string& range) {
    int64_t now = nowMillis();
    if (range == "1h") return iso8601(now - 3600LL * 1000);
    if (range == "24h") return iso8601(now - 24 * 3600LL * 1000);
    if (range == "7d") return iso8601(now - 7 * 24 * 3600LL * 1000);
    if (range == "30d") return iso8601(now - 30 * 24 * 3600LL * 1000);
    return iso8601(now - 7 * 24 * 3600LL * 1000);
}

void registerAnalyticsRoutes(httplib::Server& svr) {
    // Dashboard overview
    svr.Get("/api/v1/analytics/overview", [](const httplib::Request& req, httplib::Response& res) {
        std::string projectId = queryStr(req, "projectId");
        std::string from = queryStr(req, "from");
        if (from.empty()) from = rangeToIso(queryStr(req, "range", "7d"));
        std::string to = queryStr(req, "to");
        std::vector<Json> params;
        std::string where = " WHERE created_at >= ?";
        params.push_back(from);
        if (!to.empty()) { where += " AND created_at <= ?"; params.push_back(to); }
        if (!projectId.empty()) { where += " AND project_id = ?"; params.push_back(projectId); }

        auto totals = DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS requests, "
            "COALESCE(SUM(CASE WHEN status='COMPLETED' THEN 1 ELSE 0 END),0) AS completed, "
            "COALESCE(SUM(CASE WHEN status IN ('FAILED','TIMEOUT','REJECTED','BLOCKED','STREAM_INTERRUPTED') THEN 1 ELSE 0 END),0) AS failed, "
            "COALESCE(SUM(CASE WHEN intercepted=1 THEN 1 ELSE 0 END),0) AS intercepted, "
            "COALESCE(SUM(CASE WHEN mocked=1 THEN 1 ELSE 0 END),0) AS mocked, "
            "COALESCE(SUM(CASE WHEN replayed=1 THEN 1 ELSE 0 END),0) AS replayed, "
            "COALESCE(AVG(latency_ms),0) AS avg_latency "
            "FROM requests" + where, params);

        auto usage = DatabaseManager::instance().queryOne(
            "SELECT COALESCE(SUM(prompt_tokens),0) AS prompt_tokens, "
            "COALESCE(SUM(completion_tokens),0) AS completion_tokens, "
            "COALESCE(SUM(total_tokens),0) AS total_tokens, "
            "COALESCE(SUM(cost),0) AS total_cost FROM api_usage" + where, params);

        Json out;
        out["requests"] = totals.value("requests", 0);
        out["completed"] = totals.value("completed", 0);
        out["failed"] = totals.value("failed", 0);
        out["intercepted"] = totals.value("intercepted", 0);
        out["mocked"] = totals.value("mocked", 0);
        out["replayed"] = totals.value("replayed", 0);
        out["avgLatencyMs"] = (int64_t)totals.value("avg_latency", 0.0);
        out["promptTokens"] = usage.value("prompt_tokens", 0);
        out["completionTokens"] = usage.value("completion_tokens", 0);
        out["totalTokens"] = usage.value("total_tokens", 0);
        out["totalCost"] = usage.value("total_cost", 0.0);
        out["from"] = from;
        jsonOk(res, out);
    });

    // Time series (requests + tokens per bucket)
    svr.Get("/api/v1/analytics/timeseries", [](const httplib::Request& req, httplib::Response& res) {
        std::string projectId = queryStr(req, "projectId");
        std::string from = queryStr(req, "from");
        if (from.empty()) from = rangeToIso(queryStr(req, "range", "24h"));
        std::vector<Json> params;
        std::string where = " WHERE created_at >= ?";
        params.push_back(from);
        if (!projectId.empty()) { where += " AND project_id = ?"; params.push_back(projectId); }
        // Group by hour (substr to hour) using ISO strings.
        auto rows = DatabaseManager::instance().query(
            "SELECT substr(created_at,1,13) AS bucket, COUNT(*) AS count, "
            "COALESCE(AVG(latency_ms),0) AS avg_latency FROM requests" + where +
            " GROUP BY bucket ORDER BY bucket ASC", params);
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"bucket", r.value("bucket", "")}, {"count", r.value("count", 0)},
                           {"avgLatencyMs", (int64_t)r.value("avg_latency", 0.0)}});
        jsonOk(res, arr);
    });

    // Breakdown by model
    svr.Get("/api/v1/analytics/by-model", [](const httplib::Request& req, httplib::Response& res) {
        std::string projectId = queryStr(req, "projectId");
        std::string from = queryStr(req, "from");
        if (from.empty()) from = rangeToIso(queryStr(req, "range", "7d"));
        std::vector<Json> params;
        std::string where = " WHERE created_at >= ?";
        params.push_back(from);
        if (!projectId.empty()) { where += " AND project_id = ?"; params.push_back(projectId); }
        auto rows = DatabaseManager::instance().query(
            "SELECT model, COUNT(*) AS count, COALESCE(SUM(total_tokens),0) AS tokens, "
            "COALESCE(SUM(cost),0) AS cost FROM api_usage" + where +
            " GROUP BY model ORDER BY count DESC LIMIT 50", params);
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"model", r.value("model", "")}, {"count", r.value("count", 0)},
                           {"tokens", r.value("tokens", 0)}, {"cost", r.value("cost", 0.0)}});
        jsonOk(res, arr);
    });

    // Usage list
    svr.Get("/api/v1/analytics/usage", [](const httplib::Request& req, httplib::Response& res) {
        std::string projectId = queryStr(req, "projectId");
        std::string from = queryStr(req, "from");
        if (from.empty()) from = rangeToIso(queryStr(req, "range", "7d"));
        int limit = queryInt(req, "limit", 100);
        if (limit > 1000) limit = 1000;
        std::vector<Json> params;
        std::string where = " WHERE created_at >= ?";
        params.push_back(from);
        if (!projectId.empty()) { where += " AND project_id = ?"; params.push_back(projectId); }
        params.push_back(limit);
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM api_usage" + where + " ORDER BY created_at DESC LIMIT ?", params);
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"id", r.value("id", "")}, {"requestId", r.value("request_id", "")},
                           {"model", r.value("model", "")}, {"providerId", r.value("provider_id", "")},
                           {"promptTokens", r.value("prompt_tokens", 0)},
                           {"completionTokens", r.value("completion_tokens", 0)},
                           {"totalTokens", r.value("total_tokens", 0)},
                           {"cacheTokens", r.value("cache_tokens", 0)},
                           {"reasoningTokens", r.value("reasoning_tokens", 0)},
                           {"tokenSource", r.value("token_source", "")},
                           {"cost", r.value("cost", 0.0)}, {"currency", r.value("currency", "USD")},
                           {"createdAt", r.value("created_at", "")}});
        jsonOk(res, arr);
    });

    // Breakdown by agent source
    svr.Get("/api/v1/analytics/by-agent", [](const httplib::Request& req, httplib::Response& res) {
        std::string projectId = queryStr(req, "projectId");
        std::string from = rangeToIso(queryStr(req, "range", "7d"));
        std::vector<Json> params;
        std::string where = " WHERE created_at >= ?";
        params.push_back(from);
        if (!projectId.empty()) { where += " AND project_id = ?"; params.push_back(projectId); }
        auto rows = DatabaseManager::instance().query(
            "SELECT agent_source, COUNT(*) AS count FROM requests" + where +
            " GROUP BY agent_source ORDER BY count DESC LIMIT 50", params);
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"agentSource", r.value("agent_source", "")},
                           {"count", r.value("count", 0)}});
        jsonOk(res, arr);
    });
}

} // namespace api
} // namespace agentlens
