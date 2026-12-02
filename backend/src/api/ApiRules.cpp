#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/rules/RuleEngine.h"

namespace agentlens {
namespace api {

void registerRuleRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/rules", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, RuleEngine::instance().listRules(queryStr(req, "projectId")));
    });
    svr.Post("/api/v1/rules", [](const httplib::Request& req, httplib::Response& res) {
        Json rule = RuleEngine::instance().createRule(bodyJson(req));
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RuleUpdate, "rule", rule.value("id", ""), bodyJson(req));
        jsonOk(res, rule, 201);
    });

    // NOTE: specific routes must be registered before the generic /rules/{id}
    // regex route, otherwise "logs"/"test"/"simulate" are captured as ids.
    svr.Get("/api/v1/rules/logs", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, RuleEngine::instance().listExecutionLogs(queryStr(req, "requestId"),
                                                             queryInt(req, "limit", 100)));
    });
    svr.Post("/api/v1/rules/test", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        jsonOk(res, RuleEngine::instance().testRule(b.value("rule", Json::object()),
                                                    b.value("body", Json::object()),
                                                    b.value("path", "/v1/chat/completions"),
                                                    b.value("method", "POST"),
                                                    b.value("model", "")));
    });
    svr.Post("/api/v1/rules/simulate", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        jsonOk(res, RuleEngine::instance().simulate(b.value("projectId", ""),
                                                    b.value("body", Json::object()),
                                                    b.value("path", "/v1/chat/completions"),
                                                    b.value("method", "POST"),
                                                    b.value("model", "")));
    });

    svr.Get(R"(/api/v1/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json r = RuleEngine::instance().getRule(req.matches[1]);
        if (r.is_null()) { jsonError(res, 404, "rule not found", "not_found"); return; }
        jsonOk(res, r);
    });
    svr.Put(R"(/api/v1/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json r = RuleEngine::instance().updateRule(req.matches[1], bodyJson(req));
        if (r.is_null()) { jsonError(res, 404, "rule not found", "not_found"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RuleUpdate, "rule", req.matches[1], bodyJson(req));
        jsonOk(res, r);
    });
    svr.Delete(R"(/api/v1/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = RuleEngine::instance().deleteRule(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RuleUpdate, "rule", req.matches[1], Json{{"deleted", ok}},
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });
}

} // namespace api
} // namespace agentlens
