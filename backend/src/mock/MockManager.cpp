#include "agentlens/mock/MockManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {

MockManager& MockManager::instance() {
    static MockManager inst;
    return inst;
}

void MockManager::setEnabled(bool on) {
    std::lock_guard<std::mutex> lk(mu_);
    enabled_ = on;
}
bool MockManager::enabled() const {
    std::lock_guard<std::mutex> lk(mu_);
    return enabled_;
}

Json MockManager::scenarioToJson(const Json& row) {
    Json s;
    s["id"] = row.value("id", "");
    s["projectId"] = row.value("project_id", "");
    s["name"] = row.value("name", "");
    s["description"] = row.value("description", "");
    s["enabled"] = row.value("enabled", 1) != 0;
    s["match"] = parseJsonOrDefault(row.value("match_json", "{}"), Json::object());
    s["createdAt"] = row.value("created_at", "");
    s["updatedAt"] = row.value("updated_at", "");
    return s;
}

Json MockManager::stepToJson(const Json& row) {
    Json s;
    s["id"] = row.value("id", "");
    s["scenarioId"] = row.value("scenario_id", "");
    s["stepNo"] = row.value("step_no", 0);
    s["kind"] = row.value("kind", "text");
    s["statusCode"] = row.value("status_code", 200);
    s["body"] = row.value("body_text", "");
    s["headers"] = parseJsonOrDefault(row.value("headers_json", "{}"), Json::object());
    s["delayMs"] = row.value("delay_ms", 0);
    s["stream"] = row.value("stream", 0) != 0;
    s["finishReason"] = row.value("finish_reason", "stop");
    s["match"] = parseJsonOrDefault(row.value("match_json", "{}"), Json::object());
    return s;
}

Json MockManager::listScenarios(const std::string& projectId) {
    std::vector<Json> rows;
    if (projectId.empty())
        rows = DatabaseManager::instance().query("SELECT * FROM mock_scenarios ORDER BY created_at ASC");
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM mock_scenarios WHERE project_id=? OR project_id='' ORDER BY created_at ASC", {projectId});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(scenarioToJson(r));
    return out;
}

Json MockManager::getScenario(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM mock_scenarios WHERE id=?", {id});
    if (row.is_null()) return Json();
    Json s = scenarioToJson(row);
    s["steps"] = listSteps(id);
    return s;
}

Json MockManager::createScenario(const Json& input) {
    std::string id = input.value("id", generateId("mock"));
    std::string now = iso8601Now();
    Json match = input.value("match", Json::object());
    DatabaseManager::instance().execute(
        "INSERT INTO mock_scenarios (id, project_id, name, description, enabled, match_json, created_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?)",
        {id, input.value("projectId", ""), input.value("name", "Scenario"),
         input.value("description", ""), input.value("enabled", true) ? 1 : 0, match.dump(), now, now});
    if (input.contains("steps") && input["steps"].is_array()) {
        for (const auto& st : input["steps"]) addStep(id, st);
    }
    return getScenario(id);
}

Json MockManager::updateScenario(const std::string& id, const Json& input) {
    Json ex = getScenario(id);
    if (ex.is_null()) return Json();
    Json match = input.contains("match") ? input["match"] : ex["match"];
    DatabaseManager::instance().execute(
        "UPDATE mock_scenarios SET project_id=?, name=?, description=?, enabled=?, match_json=?, updated_at=? WHERE id=?",
        {input.value("projectId", ex.value("projectId", "")),
         input.value("name", ex.value("name", "")),
         input.value("description", ex.value("description", "")),
         input.value("enabled", ex.value("enabled", true)) ? 1 : 0,
         match.dump(), iso8601Now(), id});
    return getScenario(id);
}

bool MockManager::deleteScenario(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM mock_scenarios WHERE id=?", {id}) == 0;
}

void MockManager::resetScenario(const std::string& id) {
    DatabaseManager::instance().execute("DELETE FROM mock_executions WHERE scenario_id=?", {id});
}

Json MockManager::listSteps(const std::string& scenarioId) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM mock_steps WHERE scenario_id=? ORDER BY step_no ASC", {scenarioId});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(stepToJson(r));
    return out;
}

Json MockManager::addStep(const std::string& scenarioId, const Json& step) {
    auto cnt = DatabaseManager::instance().queryOne(
        "SELECT COALESCE(MAX(step_no),0) AS m FROM mock_steps WHERE scenario_id=?", {scenarioId});
    int nextNo = cnt.value("m", 0) + 1;
    std::string id = step.value("id", generateId("mstep"));
    Json headers = step.value("headers", Json::object());
    Json match = step.value("match", Json::object());
    DatabaseManager::instance().execute(
        "INSERT INTO mock_steps (id, scenario_id, step_no, kind, status_code, body_text, headers_json, "
        "delay_ms, stream, finish_reason, match_json, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, scenarioId, step.value("stepNo", nextNo), step.value("kind", "text"),
         step.value("statusCode", 200), step.value("body", ""), headers.dump(),
         step.value("delayMs", 0), step.value("stream", false) ? 1 : 0,
         step.value("finishReason", "stop"), match.dump(), iso8601Now()});
    return {{"id", id}};
}

Json MockManager::updateStep(const std::string& stepId, const Json& step) {
    DatabaseManager::instance().execute(
        "UPDATE mock_steps SET kind=?, status_code=?, body_text=?, headers_json=?, delay_ms=?, stream=?, "
        "finish_reason=?, match_json=? WHERE id=?",
        {step.value("kind", "text"), step.value("statusCode", 200), step.value("body", ""),
         step.value("headers", Json::object()).dump(), step.value("delayMs", 0),
         step.value("stream", false) ? 1 : 0, step.value("finishReason", "stop"),
         step.value("match", Json::object()).dump(), stepId});
    return {{"ok", true}};
}

bool MockManager::deleteStep(const std::string& stepId) {
    return DatabaseManager::instance().execute("DELETE FROM mock_steps WHERE id=?", {stepId}) == 0;
}

bool MockManager::stepMatches(const Json& matchJson, const std::string& bodyText,
                              const std::string& path, const std::string& model) {
    if (!matchJson.is_object() || matchJson.empty()) return true;
    if (matchJson.contains("path_contains") &&
        bodyText.find(matchJson["path_contains"].get<std::string>()) == std::string::npos &&
        path.find(matchJson["path_contains"].get<std::string>()) == std::string::npos)
        return false;
    if (matchJson.contains("body_contains") &&
        bodyText.find(matchJson["body_contains"].get<std::string>()) == std::string::npos)
        return false;
    if (matchJson.contains("model") && model != matchJson["model"].get<std::string>()) return false;
    if (matchJson.contains("json_path")) {
        Json b = parseJsonOrDefault(bodyText, Json::object());
        std::string p = matchJson.value("json_path", "");
        Json v = jsonValueAt(b, p);
        std::string expect = matchJson.value("json_value", "");
        std::string actual = v.is_string() ? v.get<std::string>() : v.dump();
        if (actual != expect) return false;
    }
    return true;
}

Json MockManager::resolveForRequest(const std::string& projectId, const std::string& bodyText,
                                    const std::string& path, const std::string& model) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM mock_scenarios WHERE enabled=1 AND (project_id=? OR project_id='') ORDER BY created_at ASC",
        {projectId});
    for (const auto& row : rows) {
        std::string scenarioId = row.value("id", "");
        Json scenMatch = parseJsonOrDefault(row.value("match_json", "{}"), Json::object());
        if (!stepMatches(scenMatch, bodyText, path, model)) continue;
        auto steps = DatabaseManager::instance().query(
            "SELECT * FROM mock_steps WHERE scenario_id=? ORDER BY step_no ASC", {scenarioId});
        if (steps.empty()) continue;
        auto execCnt = DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS c FROM mock_executions WHERE scenario_id=?", {scenarioId});
        int executed = execCnt.value("c", 0);
        // choose step: advance but clamp at last (so multi-turn replays last step)
        int idx = executed < (int)steps.size() ? executed : (int)steps.size() - 1;
        Json step = stepToJson(steps[idx]);
        DatabaseManager::instance().execute(
            "INSERT INTO mock_executions (id, scenario_id, request_id, step_no, created_at) VALUES (?,?,?,?,?)",
            {generateId("mexec"), scenarioId, "", step.value("stepNo", 0), iso8601Now()});
        Json result;
        result["matched"] = true;
        result["scenarioId"] = scenarioId;
        result["stepNo"] = step.value("stepNo", 0);
        result["statusCode"] = step.value("statusCode", 200);
        result["headers"] = step.value("headers", Json::object());
        result["body"] = step.value("body", "");
        result["delayMs"] = step.value("delayMs", 0);
        result["stream"] = step.value("stream", false);
        result["finishReason"] = step.value("finishReason", "stop");
        result["kind"] = step.value("kind", "text");
        return result;
    }
    return {{"matched", false}};
}

Json MockManager::buildFault(const std::string& kind, const Json& params, const std::string& model,
                             const std::string& protocol) {
    Json out;
    out["matched"] = true;
    out["kind"] = kind;
    int status = params.value("statusCode", 500);
    std::string message = params.value("message", "Injected fault");
    int delayMs = params.value("delayMs", 0);
    out["delayMs"] = delayMs;
    out["stream"] = false;

    if (kind == "http_error") {
        Json errBody;
        if (protocol == "anthropic") {
            errBody = {{"type", "error"}, {"error", {{"type", "api_error"}, {"message", message}}}};
        } else {
            errBody = {{"error", {{"message", message}, {"type", "server_error"}, {"code", status}}}};
        }
        out["statusCode"] = status;
        out["body"] = errBody.dump();
        out["headers"] = {{"Content-Type", "application/json"}};
    } else if (kind == "delay") {
        out["statusCode"] = 200;
        out["body"] = buildTextResponse(model, "Delayed response", protocol);
        out["headers"] = {{"Content-Type", "application/json"}};
    } else if (kind == "disconnect") {
        out["statusCode"] = 0;
        out["disconnect"] = true;
        out["body"] = "";
    } else if (kind == "invalid_json") {
        out["statusCode"] = 200;
        out["body"] = "{ this is not valid json ";
        out["headers"] = {{"Content-Type", "application/json"}};
    } else if (kind == "empty") {
        out["statusCode"] = 200;
        out["body"] = "";
        out["headers"] = {{"Content-Type", "application/json"}};
    } else if (kind == "timeout") {
        out["statusCode"] = 0;
        out["timeout"] = true;
        out["body"] = "";
    } else {
        out["statusCode"] = status;
        out["body"] = message;
    }
    return out;
}

Json MockManager::listExecutions(const std::string& scenarioId, int limit) {
    std::vector<Json> rows;
    if (scenarioId.empty())
        rows = DatabaseManager::instance().query("SELECT * FROM mock_executions ORDER BY created_at DESC LIMIT ?", {limit});
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM mock_executions WHERE scenario_id=? ORDER BY created_at DESC LIMIT ?", {scenarioId, limit});
    Json out = Json::array();
    for (const auto& r : rows)
        out.push_back({{"id", r.value("id", "")}, {"scenarioId", r.value("scenario_id", "")},
                       {"stepNo", r.value("step_no", 0)}, {"createdAt", r.value("created_at", "")}});
    return out;
}

// Build a text response body in the target protocol's shape.
std::string buildTextResponse(const std::string& model, const std::string& text,
                              const std::string& protocol) {
    if (protocol == "anthropic") {
        Json j = {{"id", "msg_mock_" + randomHex(4)}, {"type", "message"}, {"role", "assistant"},
                  {"model", model}, {"content", Json::array({{{"type", "text"}, {"text", text}}})},
                  {"stop_reason", "end_turn"},
                  {"usage", {{"input_tokens", 10}, {"output_tokens", 20}}}};
        return j.dump();
    }
    if (protocol == "gemini") {
        Json j = {{"candidates", Json::array({{{"content", {{"role", "model"},
                                                            {"parts", Json::array({{{"text", text}}})}}},
                                               {"finishReason", "STOP"}}})},
                  {"usageMetadata", {{"promptTokenCount", 10}, {"candidatesTokenCount", 20},
                                     {"totalTokenCount", 30}}}};
        return j.dump();
    }
    Json j = {{"id", "chatcmpl-mock-" + randomHex(4)}, {"object", "chat.completion"},
              {"created", nowMillis() / 1000}, {"model", model},
              {"choices", Json::array({{{"index", 0},
                                        {"message", {{"role", "assistant"}, {"content", text}}},
                                        {"finish_reason", "stop"}}})},
              {"usage", {{"prompt_tokens", 10}, {"completion_tokens", 20}, {"total_tokens", 30}}}};
    return j.dump();
}

} // namespace agentlens
