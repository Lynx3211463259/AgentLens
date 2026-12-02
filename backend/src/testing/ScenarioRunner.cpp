#include "agentlens/testing/ScenarioRunner.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <chrono>

namespace agentlens {

ScenarioRunner& ScenarioRunner::instance() {
    static ScenarioRunner inst;
    return inst;
}

Json ScenarioRunner::listScenarios(const std::string& projectId) {
    std::vector<Json> rows;
    if (projectId.empty())
        rows = DatabaseManager::instance().query("SELECT * FROM test_scenarios ORDER BY created_at DESC");
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM test_scenarios WHERE project_id=? OR project_id='' ORDER BY created_at DESC",
            {projectId});
    Json out = Json::array();
    for (const auto& r : rows) {
        out.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                       {"name", r.value("name", "")}, {"description", r.value("description", "")},
                       {"version", r.value("version", 1)},
                       {"createdAt", r.value("created_at", "")}});
    }
    return out;
}

Json ScenarioRunner::getScenario(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM test_scenarios WHERE id=?", {id});
    if (row.is_null()) return Json();
    Json s;
    s["id"] = row.value("id", "");
    s["projectId"] = row.value("project_id", "");
    s["name"] = row.value("name", "");
    s["description"] = row.value("description", "");
    s["version"] = row.value("version", 1);
    s["createdAt"] = row.value("created_at", "");
    s["cases"] = listCases(id);
    return s;
}

Json ScenarioRunner::createScenario(const Json& input) {
    std::string id = input.value("id", generateId("scenario"));
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO test_scenarios (id, project_id, name, description, tags_json, version, notes, "
        "created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?)",
        {id, input.value("projectId", ""), input.value("name", "Scenario"),
         input.value("description", ""), input.value("tags", Json::array()).dump(), 1,
         input.value("notes", ""), now, now});
    return getScenario(id);
}

Json ScenarioRunner::updateScenario(const std::string& id, const Json& input) {
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "UPDATE test_scenarios SET name=?, description=?, notes=?, updated_at=? WHERE id=?",
        {input.value("name", "Scenario"), input.value("description", ""),
         input.value("notes", ""), now, id});
    return getScenario(id);
}

bool ScenarioRunner::deleteScenario(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM test_scenarios WHERE id=?", {id}) == 0;
}

Json ScenarioRunner::listCases(const std::string& scenarioId) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM test_cases WHERE scenario_id=? ORDER BY sort_order ASC", {scenarioId});
    Json out = Json::array();
    for (const auto& r : rows) {
        Json input = Json::object(), expect = Json::object(), mock = Json::object();
        try { input = Json::parse(r.value("input_json", "{}")); } catch (...) {}
        try { expect = Json::parse(r.value("expect_json", "{}")); } catch (...) {}
        try { mock = Json::parse(r.value("mock_json", "{}")); } catch (...) {}
        out.push_back({{"id", r.value("id", "")}, {"scenarioId", r.value("scenario_id", "")},
                       {"name", r.value("name", "")}, {"sortOrder", r.value("sort_order", 0)},
                       {"groupName", r.value("group_name", "")}, {"type", r.value("type", "chat")},
                       {"input", input}, {"expect", expect}, {"model", r.value("model", "")},
                       {"mock", mock}});
    }
    return out;
}

Json ScenarioRunner::addCase(const std::string& scenarioId, const Json& input) {
    std::string id = generateId("case");
    auto cnt = DatabaseManager::instance().queryOne(
        "SELECT COALESCE(MAX(sort_order),0) AS m FROM test_cases WHERE scenario_id=?", {scenarioId});
    int order = cnt.value("m", 0) + 1;
    DatabaseManager::instance().execute(
        "INSERT INTO test_cases (id, scenario_id, name, sort_order, group_name, type, input_json, "
        "expect_json, model, mock_json, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?)",
        {id, scenarioId, input.value("name", "Case"), order, input.value("groupName", ""),
         input.value("type", "chat"), input.value("input", Json::object()).dump(),
         input.value("expect", Json::object()).dump(), input.value("model", ""),
         input.value("mock", Json::object()).dump(), iso8601Now()});
    return getScenario(scenarioId);
}

bool ScenarioRunner::deleteCase(const std::string& caseId) {
    return DatabaseManager::instance().execute("DELETE FROM test_cases WHERE id=?", {caseId}) == 0;
}

static bool evaluateExpectation(const Json& expect, int statusCode, const std::string& outputText,
                                int64_t latencyMs, const Json& toolCalls, std::string& reason) {
    if (expect.contains("statusCode")) {
        int want = expect["statusCode"].get<int>();
        if (want != statusCode) { reason = "status " + std::to_string(statusCode) + " != " + std::to_string(want); return false; }
    }
    if (expect.contains("contains") && expect["contains"].is_string()) {
        if (outputText.find(expect["contains"].get<std::string>()) == std::string::npos) {
            reason = "output does not contain expected text"; return false;
        }
    }
    if (expect.contains("notContains") && expect["notContains"].is_string()) {
        if (outputText.find(expect["notContains"].get<std::string>()) != std::string::npos) {
            reason = "output contains forbidden text"; return false;
        }
    }
    if (expect.contains("maxLatencyMs") && expect["maxLatencyMs"].is_number()) {
        int64_t maxL = expect["maxLatencyMs"].get<int64_t>();
        if (latencyMs > maxL) { reason = "latency exceeded"; return false; }
    }
    if (expect.contains("toolName") && expect["toolName"].is_string()) {
        std::string want = expect["toolName"].get<std::string>();
        bool found = false;
        if (toolCalls.is_array())
            for (const auto& t : toolCalls)
                if (t.value("name", "") == want) found = true;
        if (!found) { reason = "expected tool not called: " + want; return false; }
    }
    return true;
}

Json ScenarioRunner::runScenario(const std::string& scenarioId, const Json& options) {
    Json scenario = getScenario(scenarioId);
    if (scenario.is_null()) return Json({{"error", "scenario not found"}});

    bool forceMock = options.value("useMock", true);
    bool prevMock = MockManager::instance().enabled();
    if (forceMock) MockManager::instance().setEnabled(true);

    std::string runId = generateId("testrun");
    std::string startIso = iso8601Now();
    Json cases = scenario.value("cases", Json::array());
    DatabaseManager::instance().execute(
        "INSERT INTO test_runs (id, scenario_id, status, total, passed, failed, skipped, started_at, "
        "ended_at, report_json) VALUES (?,?,?,?,?,?,?,?,?,?)",
        {runId, scenarioId, "running", (int)cases.size(), 0, 0, 0, startIso, "", "{}"});

    int passed = 0, failed = 0, skipped = 0;
    Json results = Json::array();
    for (const auto& c : cases) {
        std::string caseId = c.value("id", "");
        std::string caseName = c.value("name", "");
        Json input = c.value("input", Json::object());
        Json expect = c.value("expect", Json::object());
        std::string model = c.value("model", input.value("model", ""));
        std::string path = input.value("path", "/v1/chat/completions");
        std::string body = input.contains("body") ? input["body"].dump()
                          : input.value("bodyText", "{}");
        if (input.contains("body") && input["body"].is_string())
            body = input["body"].get<std::string>();
        if (body == "{}" || body.empty()) body = input.dump();

        int64_t t0 = nowMillis();
        Json meta;
        ProxyEngine::ReplayOptions opts;
        opts.modelOverride = model;
        opts.providerIdOverride = input.value("providerId", "");
        opts.projectId = scenario.value("projectId", "");
        opts.stream = false;
        ProxyResult res = ProxyEngine::instance().replay(path, body, opts, meta);
        int64_t latency = nowMillis() - t0;

        std::string outputText = meta.value("outputText", "");
        int statusCode = meta.value("statusCode", res.statusCode);
        Json toolCalls = meta.value("toolCalls", Json::array());
        std::string reason;
        bool ok = evaluateExpectation(expect, statusCode, outputText, latency, toolCalls, reason);
        std::string status = ok ? "passed" : "failed";
        if (ok) passed++; else failed++;

        DatabaseManager::instance().execute(
            "INSERT INTO test_results (id, run_id, case_id, case_name, status, expected, actual, "
            "detail_json, duration_ms, created_at) VALUES (?,?,?,?,?,?,?,?,?,?)",
            {generateId("testres"), runId, caseId, caseName, status, expect.dump(),
             truncate(outputText, 2000), Json({{"reason", reason}, {"statusCode", statusCode},
             {"latencyMs", latency}}).dump(), (int)latency, iso8601Now()});
        results.push_back({{"caseId", caseId}, {"name", caseName}, {"status", status},
                           {"reason", reason}, {"statusCode", statusCode}, {"latencyMs", latency},
                           {"outputText", truncate(outputText, 500)}});
    }

    if (forceMock) MockManager::instance().setEnabled(prevMock);

    DatabaseManager::instance().execute(
        "UPDATE test_runs SET status=?, passed=?, failed=?, skipped=?, ended_at=?, report_json=? WHERE id=?",
        {"completed", passed, failed, skipped, iso8601Now(),
         Json({{"results", results}}).dump(), runId});

    Json out;
    out["runId"] = runId;
    out["scenarioId"] = scenarioId;
    out["total"] = (int)cases.size();
    out["passed"] = passed;
    out["failed"] = failed;
    out["skipped"] = skipped;
    out["results"] = results;
    return out;
}

Json ScenarioRunner::listRuns(const std::string& scenarioId, int limit) {
    if (limit > 200) limit = 200;
    std::vector<Json> rows;
    if (scenarioId.empty())
        rows = DatabaseManager::instance().query(
            "SELECT * FROM test_runs ORDER BY started_at DESC LIMIT ?", {limit});
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM test_runs WHERE scenario_id=? ORDER BY started_at DESC LIMIT ?",
            {scenarioId, limit});
    Json out = Json::array();
    for (const auto& r : rows)
        out.push_back({{"id", r.value("id", "")}, {"scenarioId", r.value("scenario_id", "")},
                       {"status", r.value("status", "")}, {"total", r.value("total", 0)},
                       {"passed", r.value("passed", 0)}, {"failed", r.value("failed", 0)},
                       {"skipped", r.value("skipped", 0)}, {"startedAt", r.value("started_at", "")},
                       {"endedAt", r.value("ended_at", "")}});
    return out;
}

Json ScenarioRunner::getRun(const std::string& runId) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM test_runs WHERE id=?", {runId});
    if (row.is_null()) return Json();
    Json run;
    run["id"] = row.value("id", "");
    run["scenarioId"] = row.value("scenario_id", "");
    run["status"] = row.value("status", "");
    run["total"] = row.value("total", 0);
    run["passed"] = row.value("passed", 0);
    run["failed"] = row.value("failed", 0);
    run["skipped"] = row.value("skipped", 0);
    run["startedAt"] = row.value("started_at", "");
    run["endedAt"] = row.value("ended_at", "");
    auto results = DatabaseManager::instance().query(
        "SELECT * FROM test_results WHERE run_id=? ORDER BY created_at ASC", {runId});
    Json arr = Json::array();
    for (const auto& r : results) {
        Json detail = Json::object();
        try { detail = Json::parse(r.value("detail_json", "{}")); } catch (...) {}
        arr.push_back({{"id", r.value("id", "")}, {"caseId", r.value("case_id", "")},
                       {"caseName", r.value("case_name", "")}, {"status", r.value("status", "")},
                       {"expected", r.value("expected", "")}, {"actual", r.value("actual", "")},
                       {"detail", detail}, {"durationMs", r.value("duration_ms", 0)}});
    }
    run["results"] = arr;
    return run;
}

} // namespace agentlens
