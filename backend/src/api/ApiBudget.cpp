#include "agentlens/api/ApiRouter.h"
#include <sqlite3.h>
#include "agentlens/api/ApiUtil.h"
#include "agentlens/analytics/BudgetEvaluator.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/TimeUtil.h"

namespace agentlens {
namespace api {

namespace {

Json rowToBudget(const Json& r) {
    return Json{{"id", r.value("id", "")},
                {"projectId", r.value("project_id", "")},
                {"name", r.value("name", "")},
                {"scope", r.value("scope", "global")},
                {"scopeId", r.value("scope_id", "")},
                {"metric", r.value("metric", "cost")},
                {"threshold", r.value("threshold", 0.0)},
                {"period", r.value("period", "1h")},
                {"enabled", r.value("enabled", 1) != 0},
                {"cooldownSeconds", r.value("cooldown_seconds", 3600)},
                {"createdAt", r.value("created_at", "")},
                {"updatedAt", r.value("updated_at", "")}};
}

bool jsonBool(const Json& j, const std::string& key, bool def) {
    if (!j.contains(key)) return def;
    const Json& v = j[key];
    if (v.is_boolean()) return v.get<bool>();
    if (v.is_number()) return v.get<int>() != 0;
    return def;
}

bool validMetric(const std::string& m) {
    return m == "cost" || m == "tokens" || m == "requests" || m == "latency";
}

bool validScope(const std::string& s) {
    return s == "global" || s == "model" || s == "provider" || s == "project";
}

} // namespace

void registerBudgetRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/budgets", [](const httplib::Request& req, httplib::Response& res) {
        std::vector<Json> params;
        std::string where;
        std::string projectId = queryStr(req, "projectId");
        if (!projectId.empty()) {
            where = " WHERE project_id=? OR scope='global'";
            params.push_back(projectId);
        }
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM budget_rules" + where + " ORDER BY created_at DESC", params);
        Json arr = Json::array();
        for (const auto& r : rows) arr.push_back(rowToBudget(r));
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/budgets", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string metric = b.value("metric", "cost");
        std::string scope = b.value("scope", "global");
        if (!validMetric(metric) || !validScope(scope)) {
            jsonError(res, 400, "invalid metric or scope", "validation_error");
            return;
        }
        std::string id = generateId("budget");
        std::string now = iso8601Now();
        std::string name = b.value("name", id);
        DatabaseManager::instance().execute(
            "INSERT INTO budget_rules (id,project_id,name,scope,scope_id,metric,threshold,period,"
            "enabled,cooldown_seconds,created_at,updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
            {id, b.value("projectId", ""), name, scope, b.value("scopeId", ""), metric,
             b.value("threshold", 0.0), b.value("period", "1h"), jsonBool(b, "enabled", true) ? 1 : 0,
             b.value("cooldownSeconds", 3600), now, now});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "budget.create", "budget_rule", id, b);
        jsonOk(res, rowToBudget(DatabaseManager::instance().queryOne(
            "SELECT * FROM budget_rules WHERE id=?", {id})), 201);
    });

    svr.Put(R"(/api/v1/budgets/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        auto existing = DatabaseManager::instance().queryOne("SELECT * FROM budget_rules WHERE id=?", {id});
        if (existing.is_null()) { jsonError(res, 404, "budget rule not found", "not_found"); return; }
        Json b = bodyJson(req);
        std::string metric = b.value("metric", existing.value("metric", "cost"));
        std::string scope = b.value("scope", existing.value("scope", "global"));
        if (!validMetric(metric) || !validScope(scope)) {
            jsonError(res, 400, "invalid metric or scope", "validation_error");
            return;
        }
        DatabaseManager::instance().execute(
            "UPDATE budget_rules SET name=?,project_id=?,scope=?,scope_id=?,metric=?,threshold=?,"
            "period=?,enabled=?,cooldown_seconds=?,updated_at=? WHERE id=?",
            {b.value("name", existing.value("name", "")), b.value("projectId", existing.value("project_id", "")),
             scope, b.value("scopeId", existing.value("scope_id", "")), metric,
             b.value("threshold", existing.value("threshold", 0.0)),
             b.value("period", existing.value("period", "1h")),
             jsonBool(b, "enabled", existing.value("enabled", 1) != 0) ? 1 : 0,
             b.value("cooldownSeconds", existing.value("cooldown_seconds", 3600)), iso8601Now(), id});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "budget.update", "budget_rule", id, b);
        jsonOk(res, rowToBudget(DatabaseManager::instance().queryOne(
            "SELECT * FROM budget_rules WHERE id=?", {id})));
    });

    svr.Delete(R"(/api/v1/budgets/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = DatabaseManager::instance().execute("DELETE FROM budget_rules WHERE id=?", {req.matches[1]}) == SQLITE_OK;
        DatabaseManager::instance().execute("DELETE FROM budget_alert_state WHERE rule_id=?", {req.matches[1]});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "budget.delete", "budget_rule", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    svr.Get("/api/v1/budgets/status", [](const httplib::Request&, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT s.*, r.name, r.metric, r.threshold FROM budget_alert_state s "
            "LEFT JOIN budget_rules r ON r.id=s.rule_id ORDER BY s.last_fired_at DESC LIMIT 100");
        Json arr = Json::array();
        for (const auto& row : rows)
            arr.push_back(Json{{"ruleId", row.value("rule_id", "")},
                               {"name", row.value("name", "")},
                               {"metric", row.value("metric", "")},
                               {"threshold", row.value("threshold", 0.0)},
                               {"windowKey", row.value("window_key", "")},
                               {"lastFiredAt", row.value("last_fired_at", "")},
                               {"mutedUntil", row.value("muted_until", "")}});
        jsonOk(res, Json{{"enabled", ConfigManager::instance().getBool("budget.enabled", true)},
                         {"alerts", arr}});
    });

    svr.Post("/api/v1/budgets/evaluate", [](const httplib::Request&, httplib::Response& res) {
        BudgetEvaluator::instance().evaluateNow();
        jsonOk(res, Json{{"ok", true}});
    });
}

} // namespace api
} // namespace agentlens
