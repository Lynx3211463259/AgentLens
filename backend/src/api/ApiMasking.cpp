#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

namespace {

Json ruleToJson(const Json& r) {
    return Json{{"id", r.value("id", "")},
                {"kind", r.value("kind", "key")},
                {"pattern", r.value("pattern", "")},
                {"replacement", r.value("replacement", "****")},
                {"enabled", r.value("enabled", 1) != 0},
                {"scope", r.value("scope", "display,log,export")},
                {"priority", r.value("priority", 100)},
                {"createdAt", r.value("created_at", "")},
                {"updatedAt", r.value("updated_at", "")}};
}

bool validKind(const std::string& k) {
    return k == "key" || k == "value" || k == "regex" || k == "header" || k == "json_path";
}

} // namespace

void registerMaskingRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/masking/rules", [](const httplib::Request&, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM masking_rules ORDER BY priority ASC, created_at ASC");
        Json arr = Json::array();
        for (const auto& r : rows) arr.push_back(ruleToJson(r));
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/masking/rules", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string kind = b.value("kind", "key");
        if (!validKind(kind)) {
            jsonError(res, 400, "kind must be key, value, regex, header or json_path", "validation_error");
            return;
        }
        std::string pattern = b.value("pattern", "");
        if (pattern.empty()) { jsonError(res, 400, "pattern is required", "validation_error"); return; }
        std::string id = b.value("id", generateId("mask"));
        std::string now = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO masking_rules (id,kind,pattern,replacement,enabled,scope,priority,created_at,updated_at) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            {id, kind, pattern, b.value("replacement", "****"),
             b.value("enabled", true) ? 1 : 0, b.value("scope", "display,log,export"),
             b.value("priority", 100), now, now});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "masking.create", "masking_rule", id, b);
        jsonOk(res, ruleToJson(DatabaseManager::instance().queryOne(
            "SELECT * FROM masking_rules WHERE id=?", {id})), 201);
    });

    svr.Put(R"(/api/v1/masking/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto ex = DatabaseManager::instance().queryOne(
            "SELECT * FROM masking_rules WHERE id=?", {req.matches[1]});
        if (ex.is_null()) { jsonError(res, 404, "masking rule not found", "not_found"); return; }
        Json b = bodyJson(req);
        DatabaseManager::instance().execute(
            "UPDATE masking_rules SET kind=?,pattern=?,replacement=?,enabled=?,scope=?,priority=?,updated_at=? WHERE id=?",
            {b.value("kind", ex.value("kind", "key")), b.value("pattern", ex.value("pattern", "")),
             b.value("replacement", ex.value("replacement", "****")),
             b.value("enabled", ex.value("enabled", 1) != 0) ? 1 : 0,
             b.value("scope", ex.value("scope", "display,log,export")),
             b.value("priority", ex.value("priority", 100)), iso8601Now(), req.matches[1]});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "masking.update", "masking_rule", req.matches[1], b);
        jsonOk(res, ruleToJson(DatabaseManager::instance().queryOne(
            "SELECT * FROM masking_rules WHERE id=?", {req.matches[1]})));
    });

    svr.Delete(R"(/api/v1/masking/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        int rc = DatabaseManager::instance().execute(
            "DELETE FROM masking_rules WHERE id=?", {req.matches[1]});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "masking.delete", "masking_rule", req.matches[1], Json::object());
        jsonOk(res, Json{{"ok", rc == 0}});
    });

    svr.Post("/api/v1/masking/preview", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string scope = b.value("scope", "display");
        Json input = b.value("value", Json::object());
        Json out = SensitiveFilter::instance().applyRules(input, scope);
        jsonOk(res, Json{{"value", out}, {"scope", scope}});
    });
}

} // namespace api
} // namespace agentlens
