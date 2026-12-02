#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/storage/SessionGrouper.h"

namespace agentlens {
namespace api {

void registerSessionRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/sessions", [](const httplib::Request& req, httplib::Response& res) {
        Json f = Json::object();
        for (const char* p : {"projectId", "sessionId", "agentSource", "status", "from", "to"}) {
            if (req.has_param(p)) f[p] = req.get_param_value(p);
        }
        f["limit"] = queryInt(req, "limit", 50);
        f["offset"] = queryInt(req, "offset", 0);
        jsonOk(res, Json{{"items", SessionGrouper::instance().listSessions(f)},
                         {"total", SessionGrouper::instance().countSessions(f)},
                         {"limit", f["limit"]}, {"offset", f["offset"]}});
    });

    svr.Get("/api/v1/sessions/aggregate", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, SessionGrouper::instance().aggregate());
    });

    svr.Get("/api/v1/sessions/sources", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, SessionGrouper::instance().listSources());
    });

    svr.Get("/api/v1/sessions/rules", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, SessionGrouper::instance().listRules());
    });

    svr.Post("/api/v1/sessions/rules", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string kind = b.value("kind", "sessionId");
        if (kind != "sessionId" && kind != "agent" && kind != "time_window" && kind != "field") {
            jsonError(res, 400, "kind must be sessionId, agent, time_window or field", "validation_error");
            return;
        }
        std::string id = SessionGrouper::instance().upsertRule(b);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "session_rule.create", "session_rule", id, b);
        jsonOk(res, Json{{"id", id}}, 201);
    });

    svr.Put(R"(/api/v1/sessions/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string id = SessionGrouper::instance().updateRule(req.matches[1], b);
        if (id.empty()) { jsonError(res, 404, "session rule not found", "not_found"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "session_rule.update", "session_rule", id, b);
        jsonOk(res, Json{{"id", id}});
    });

    svr.Delete(R"(/api/v1/sessions/rules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = SessionGrouper::instance().deleteRule(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "session_rule.delete", "session_rule", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    svr.Post("/api/v1/sessions/regroup", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        int changed = SessionGrouper::instance().regroup(b.value("projectId", ""));
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "session.regroup", "session", "", b);
        jsonOk(res, Json{{"changed", changed}});
    });

    svr.Get(R"(/api/v1/sessions/([^/]+)/timeline)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, SessionGrouper::instance().timeline(req.matches[1],
            queryInt(req, "limit", 200), queryInt(req, "offset", 0)));
    });

    svr.Post(R"(/api/v1/sessions/([^/]+)/close)", [](const httplib::Request& req, httplib::Response& res) {
        SessionGrouper::instance().closeSession(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "session.close", "session", req.matches[1], Json::object());
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Get(R"(/api/v1/sessions/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json s = SessionGrouper::instance().getSession(req.matches[1]);
        if (s.is_null()) { jsonError(res, 404, "session not found", "not_found"); return; }
        jsonOk(res, s);
    });
}

} // namespace api
} // namespace agentlens
