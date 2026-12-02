#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/core/Scheduler.h"
#include "agentlens/testing/ScenarioRunner.h"
#include "agentlens/testing/StressTester.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

// Run a base request body across multiple models, recording comparison results.
static Json runExperiment(const Json& input) {
    std::string experimentId = input.value("id", generateId("exp"));
    std::string projectId = input.value("projectId", "");
    std::string name = input.value("name", "Experiment");
    std::string baseRequestId = input.value("baseRequestId", "");
    std::string path = input.value("path", "/v1/chat/completions");
    std::string bodyText = input.value("body", "");
    if (bodyText.empty() && !baseRequestId.empty()) {
        Json src = RequestStore::instance().getRequest(baseRequestId, true);
        if (!src.is_null()) { bodyText = src.value("body", "{}"); path = src.value("path", path); }
    }
    if (bodyText.empty()) bodyText = "{\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}";

    Json models = input.value("models", Json::array());
    if (!models.is_array() || models.empty()) return Json({{"error", "models array required"}});

    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO experiments (id, project_id, name, kind, base_request_id, status, config_json, "
        "created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?)",
        {experimentId, projectId, name, "multi_model", baseRequestId, "running", input.dump(), now, now});

    Json results = Json::array();
    for (const auto& m : models) {
        std::string modelId = m.is_string() ? m.get<std::string>() : m.value("model", "");
        std::string providerId = m.is_object() ? m.value("providerId", "") : "";
        if (modelId.empty()) continue;

        Json meta;
        ProxyEngine::ReplayOptions opts;
        opts.modelOverride = modelId;
        opts.providerIdOverride = providerId;
        opts.projectId = projectId;
        opts.experimentId = experimentId;
        ProxyResult res = ProxyEngine::instance().replay(path, bodyText, opts, meta);

        Json usage = meta.value("usage", Json::object());
        std::string outText = meta.value("outputText", "");
        std::string err = meta.value("error", "");
        DatabaseManager::instance().execute(
            "INSERT INTO experiment_results (id, experiment_id, group_id, request_id, response_id, "
            "model, provider_id, status, latency_ms, ttft_ms, tokens_json, cost, output_text, error, created_at) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            {generateId("expres"), experimentId, "", meta.value("requestId", ""), "",
             modelId, meta.value("providerId", providerId),
             err.empty() ? "ok" : "error", meta.value("latencyMs", 0), meta.value("ttftMs", 0),
             usage.dump(), 0.0, outText, err, iso8601Now()});
        results.push_back({{"model", modelId}, {"providerId", meta.value("providerId", providerId)},
                           {"status", err.empty() ? "ok" : "error"},
                           {"latencyMs", meta.value("latencyMs", 0)},
                           {"ttftMs", meta.value("ttftMs", 0)},
                           {"tokens", usage}, {"outputText", outText}, {"error", err}});
    }

    DatabaseManager::instance().execute(
        "UPDATE experiments SET status=?, updated_at=? WHERE id=?", {"completed", iso8601Now(), experimentId});

    return Json{{"id", experimentId}, {"name", name}, {"results", results}};
}

void registerLabRoutes(httplib::Server& svr) {
    // ---- Experiments ----
    svr.Get("/api/v1/experiments", [](const httplib::Request& req, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM experiments ORDER BY created_at DESC LIMIT ?", {queryInt(req, "limit", 50)});
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                           {"name", r.value("name", "")}, {"kind", r.value("kind", "")},
                           {"status", r.value("status", "")}, {"createdAt", r.value("created_at", "")}});
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/experiments/run", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, runExperiment(bodyJson(req)), 201);
    });

    svr.Get(R"(/api/v1/experiments/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne(
            "SELECT * FROM experiments WHERE id=?", {req.matches[1]});
        if (row.is_null()) { jsonError(res, 404, "experiment not found", "not_found"); return; }
        Json out;
        out["id"] = row.value("id", "");
        out["name"] = row.value("name", "");
        out["status"] = row.value("status", "");
        out["createdAt"] = row.value("created_at", "");
        auto results = DatabaseManager::instance().query(
            "SELECT * FROM experiment_results WHERE experiment_id=? ORDER BY created_at ASC",
            {req.matches[1]});
        Json arr = Json::array();
        for (const auto& r : results) {
            Json tokens = Json::object();
            try { tokens = Json::parse(r.value("tokens_json", "{}")); } catch (...) {}
            arr.push_back({{"id", r.value("id", "")}, {"model", r.value("model", "")},
                           {"providerId", r.value("provider_id", "")}, {"status", r.value("status", "")},
                           {"latencyMs", r.value("latency_ms", 0)}, {"ttftMs", r.value("ttft_ms", 0)},
                           {"tokens", tokens}, {"outputText", r.value("output_text", "")},
                           {"error", r.value("error", "")}});
        }
        out["results"] = arr;
        jsonOk(res, out);
    });

    // ---- Scenario tests ----
    svr.Get("/api/v1/lab/scenarios", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().listScenarios(queryStr(req, "projectId")));
    });
    svr.Post("/api/v1/lab/scenarios", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().createScenario(bodyJson(req)), 201);
    });
    svr.Get(R"(/api/v1/lab/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json s = ScenarioRunner::instance().getScenario(req.matches[1]);
        if (s.is_null()) { jsonError(res, 404, "scenario not found", "not_found"); return; }
        jsonOk(res, s);
    });
    svr.Put(R"(/api/v1/lab/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().updateScenario(req.matches[1], bodyJson(req)));
    });
    svr.Delete(R"(/api/v1/lab/scenarios/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, Json{{"ok", ScenarioRunner::instance().deleteScenario(req.matches[1])}});
    });
    svr.Post(R"(/api/v1/lab/scenarios/([^/]+)/cases)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().addCase(req.matches[1], bodyJson(req)), 201);
    });
    svr.Delete(R"(/api/v1/lab/cases/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, Json{{"ok", ScenarioRunner::instance().deleteCase(req.matches[1])}});
    });
    svr.Post(R"(/api/v1/lab/scenarios/([^/]+)/run)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().runScenario(req.matches[1], bodyJson(req)), 201);
    });
    svr.Get("/api/v1/lab/runs", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScenarioRunner::instance().listRuns(queryStr(req, "scenarioId"),
                                                        queryInt(req, "limit", 50)));
    });
    svr.Get(R"(/api/v1/lab/runs/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json r = ScenarioRunner::instance().getRun(req.matches[1]);
        if (r.is_null()) { jsonError(res, 404, "run not found", "not_found"); return; }
        jsonOk(res, r);
    });

    // ---- Stress test ----
    svr.Post("/api/v1/lab/stress", [](const httplib::Request& req, httplib::Response& res) {
        Json options = bodyJson(req);
        std::string jobId = generateId("stressjob");
        std::string now = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO schedule_runs (id,schedule_id,status,job_id,error,started_at,ended_at,result_json) "
            "VALUES (?,?,?,?,?,?,?,?)",
            {jobId, "", "queued", jobId, "", now, "", options.dump()});
        Scheduler::instance().submit([options, jobId]() {
            Json result = StressTester::instance().run(options);
            DatabaseManager::instance().execute(
                "UPDATE schedule_runs SET status=?, error=?, ended_at=?, result_json=? WHERE id=?",
                {result.value("failed", 0) > 0 ? "completed_with_errors" : "completed", "",
                 iso8601Now(), result.dump(), jobId});
        });
        jsonOk(res, Json{{"jobId", jobId}, {"status", "queued"}}, 202);
    });
}

} // namespace api
} // namespace agentlens
