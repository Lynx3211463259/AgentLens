#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"

namespace agentlens {
namespace api {

namespace {

Json rowToAudit(const Json& r) {
    return Json{{"id", r.value("id", "")},
                {"actor", r.value("actor", "")},
                {"action", r.value("action", "")},
                {"resourceType", r.value("resource_type", "")},
                {"resourceId", r.value("resource_id", "")},
                {"detail", parseJsonOrDefault(r.value("detail_json", "{}"), Json::object())},
                {"result", r.value("result", "success")},
                {"createdAt", r.value("created_at", "")}};
}

std::string auditWhere(const httplib::Request& req, std::vector<Json>& params) {
    std::vector<std::string> clauses;
    auto eq = [&](const char* param, const char* col) {
        std::string v = queryStr(req, param);
        if (!v.empty()) { clauses.push_back(std::string(col) + " = ?"); params.push_back(v); }
    };
    eq("actor", "actor");
    eq("action", "action");
    eq("resourceType", "resource_type");
    eq("resourceId", "resource_id");
    eq("result", "result");
    std::string from = queryStr(req, "from");
    std::string to = queryStr(req, "to");
    if (!from.empty()) { clauses.push_back("created_at >= ?"); params.push_back(from); }
    if (!to.empty()) { clauses.push_back("created_at <= ?"); params.push_back(to); }
    if (clauses.empty()) return "";
    return " WHERE " + join(clauses, " AND ");
}

} // namespace

void registerAuditRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/audit", [](const httplib::Request& req, httplib::Response& res) {
        std::vector<Json> params;
        std::string where = auditWhere(req, params);
        int limit = queryInt(req, "limit", 50);
        int offset = queryInt(req, "offset", 0);
        if (limit < 1 || limit > 500) limit = 50;
        std::vector<Json> countParams = params;
        params.push_back(limit);
        params.push_back(offset);
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM audit_logs" + where + " ORDER BY created_at DESC LIMIT ? OFFSET ?", params);
        int total = DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS c FROM audit_logs" + where, countParams).value("c", 0);
        Json items = Json::array();
        for (const auto& row : rows) items.push_back(rowToAudit(row));
        jsonOk(res, Json{{"items", items}, {"total", total}, {"limit", limit}, {"offset", offset}});
    });

    svr.Get("/api/v1/audit/export", [](const httplib::Request& req, httplib::Response& res) {
        std::vector<Json> params;
        std::string where = auditWhere(req, params);
        params.push_back(5000);
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM audit_logs" + where + " ORDER BY created_at DESC LIMIT ?", params);
        Json arr = Json::array();
        for (const auto& row : rows) arr.push_back(rowToAudit(row));
        res.status = 200;
        res.set_header("Content-Type", "application/json; charset=utf-8");
        res.set_header("Content-Disposition", "attachment; filename=\"agentlens-audit.json\"");
        res.set_content(arr.dump(2), "application/json; charset=utf-8");
    });

    svr.Get(R"(/api/v1/audit/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne(
            "SELECT * FROM audit_logs WHERE id=?", {req.matches[1]});
        if (row.is_null()) { jsonError(res, 404, "audit entry not found", "not_found"); return; }
        jsonOk(res, rowToAudit(row));
    });
}

} // namespace api
} // namespace agentlens
