#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/core/ConfigManager.h"

namespace agentlens {
namespace api {

void registerMockRoutes(httplib::Server& svr) {
    // Global toggle
    svr.Get("/api/v1/mock/status", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, Json{{"enabled", MockManager::instance().enabled()}});
    });
    svr.Post("/api/v1/mock/toggle", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        bool on = b.value("enabled", false);
        MockManager::instance().setEnabled(on);
        ConfigManager::instance().set("interception.mode", on ? "mock" : "auto");
        ConfigManager::instance().save();
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::MockToggle, "mock", "", Json{{"enabled", on}});
        jsonOk(res, Json{{"enabled", on}});
    });

    // Scenarios
    svr.Get("/api/v1/mock/scenarios", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, MockManager::instance().listScenarios(queryStr(req, "projectId")));
    });
    svr.Post("/api/v1/mock/scenarios", [](const httplib::Request& req, httplib::Response& res) {
        Json s = MockManager::instance().createScenario(bodyJson(req));
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::MockUpdate, "mock_scenario", s.value("id", ""), Json::object());
        jsonOk(res, s, 201);
    });
    svr.Get(R"(/api/v1/mock/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json s = MockManager::instance().getScenario(req.matches[1]);
        if (s.is_null()) { jsonError(res, 404, "scenario not found", "not_found"); return; }
        jsonOk(res, s);
    });
    svr.Put(R"(/api/v1/mock/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json s = MockManager::instance().updateScenario(req.matches[1], bodyJson(req));
        if (s.is_null()) { jsonError(res, 404, "scenario not found", "not_found"); return; }
        jsonOk(res, s);
    });
    svr.Delete(R"(/api/v1/mock/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, Json{{"ok", MockManager::instance().deleteScenario(req.matches[1])}});
    });
    svr.Post(R"(/api/v1/mock/scenarios/([^/]+)/reset)", [](const httplib::Request& req, httplib::Response& res) {
        MockManager::instance().resetScenario(req.matches[1]);
        jsonOk(res, Json{{"ok", true}});
    });

    // Steps
    svr.Get(R"(/api/v1/mock/scenarios/([^/]+)/steps)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, MockManager::instance().listSteps(req.matches[1]));
    });
    svr.Post(R"(/api/v1/mock/scenarios/([^/]+)/steps)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, MockManager::instance().addStep(req.matches[1], bodyJson(req)), 201);
    });
    svr.Put(R"(/api/v1/mock/steps/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, MockManager::instance().updateStep(req.matches[1], bodyJson(req)));
    });
    svr.Delete(R"(/api/v1/mock/steps/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, Json{{"ok", MockManager::instance().deleteStep(req.matches[1])}});
    });

    // Executions log
    svr.Get("/api/v1/mock/executions", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, MockManager::instance().listExecutions(queryStr(req, "scenarioId"),
                                                           queryInt(req, "limit", 100)));
    });
}

} // namespace api
} // namespace agentlens
