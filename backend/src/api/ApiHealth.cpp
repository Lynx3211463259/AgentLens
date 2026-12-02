#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

namespace {

Json rowToHealth(const Json& r) {
    return Json{{"providerId", r.value("provider_id", "")},
                {"status", r.value("status", "unknown")},
                {"consecutiveFailures", r.value("consecutive_failures", 0)},
                {"lastCheckAt", r.value("last_check_at", "")},
                {"lastError", r.value("last_error", "")},
                {"cooldownUntil", r.value("cooldown_until", "")}};
}

} // namespace

void registerHealthRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/providers/health", [](const httplib::Request& req, httplib::Response& res) {
        std::vector<Json> params;
        std::string where;
        std::string projectId = queryStr(req, "projectId");
        if (!projectId.empty()) {
            where = " WHERE p.project_id=? OR p.project_id=''";
            params.push_back(projectId);
        }
        auto rows = DatabaseManager::instance().query(
            "SELECT p.id AS provider_id, p.name AS provider_name, "
            "COALESCE(h.status,'unknown') AS status, "
            "COALESCE(h.consecutive_failures,0) AS consecutive_failures, "
            "COALESCE(h.last_check_at,'') AS last_check_at, "
            "COALESCE(h.last_error,'') AS last_error, "
            "COALESCE(h.cooldown_until,'') AS cooldown_until "
            "FROM providers p LEFT JOIN provider_health h ON h.provider_id=p.id" + where +
            " ORDER BY p.created_at ASC", params);
        Json arr = Json::array();
        for (const auto& r : rows) {
            Json item = rowToHealth(r);
            item["providerName"] = r.value("provider_name", "");
            arr.push_back(item);
        }
        jsonOk(res, Json{{"enabled", ConfigManager::instance().getBool("health.enabled", true)},
                         {"failoverEnabled", ConfigManager::instance().getBool("health.failoverEnabled", true)},
                         {"providers", arr}});
    });

    svr.Post(R"(/api/v1/providers/([^/]+)/health/probe)", [](const httplib::Request& req, httplib::Response& res) {
        Json row = HealthMonitor::instance().probeNow(req.matches[1]);
        if (row.is_null()) { jsonError(res, 404, "provider not found", "not_found"); return; }
        jsonOk(res, rowToHealth(row));
    });

    svr.Get("/api/v1/failover/log", [](const httplib::Request& req, httplib::Response& res) {
        int limit = queryInt(req, "limit", 100);
        if (limit < 1 || limit > 1000) limit = 100;
        auto rows = DatabaseManager::instance().query(
            "SELECT id, from_provider, to_provider, request_id, reason, created_at "
            "FROM failover_log ORDER BY created_at DESC LIMIT ?", {limit});
        Json arr = Json::array();
        for (const auto& r : rows) {
            arr.push_back(Json{{"id", r.value("id", "")},
                               {"fromProvider", r.value("from_provider", "")},
                               {"toProvider", r.value("to_provider", "")},
                               {"requestId", r.value("request_id", "")},
                               {"reason", r.value("reason", "")},
                               {"createdAt", r.value("created_at", "")}});
        }
        jsonOk(res, arr);
    });
}

} // namespace api
} // namespace agentlens
