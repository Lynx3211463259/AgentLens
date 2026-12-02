#include "agentlens/rules/RuleEngine.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/core/Logger.h"
#include "agentlens/events/EventBus.h"

#include <algorithm>
#include <regex>

namespace agentlens {

RuleEngine& RuleEngine::instance() {
    static RuleEngine inst;
    return inst;
}

Json RuleEngine::ruleToJson(const Json& row) {
    Json r;
    r["id"] = row.value("id", "");
    r["projectId"] = row.value("project_id", "");
    r["name"] = row.value("name", "");
    r["description"] = row.value("description", "");
    r["enabled"] = row.value("enabled", 1) != 0;
    r["priority"] = row.value("priority", 100);
    r["matchMode"] = row.value("match_mode", "all");
    r["conditions"] = parseJsonOrDefault(row.value("conditions_json", "[]"), Json::array());
    r["actions"] = parseJsonOrDefault(row.value("actions_json", "[]"), Json::array());
    r["createdAt"] = row.value("created_at", "");
    r["updatedAt"] = row.value("updated_at", "");
    return r;
}

static Json parseConditions(const Json& input) {
    return input.value("conditions", Json::array());
}
static Json parseActions(const Json& input) {
    return input.value("actions", Json::array());
}

Json RuleEngine::listRules(const std::string& projectId) {
    std::vector<Json> rows;
    if (projectId.empty())
        rows = DatabaseManager::instance().query("SELECT * FROM rules ORDER BY priority ASC, created_at ASC");
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM rules WHERE project_id = ? OR project_id = '' ORDER BY priority ASC, created_at ASC",
            {projectId});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(ruleToJson(r));
    return out;
}

Json RuleEngine::getRule(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM rules WHERE id=?", {id});
    if (row.is_null()) return Json();
    return ruleToJson(row);
}

Json RuleEngine::createRule(const Json& input) {
    std::string id = input.value("id", generateId("rule"));
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO rules (id, project_id, name, description, enabled, priority, match_mode, "
        "conditions_json, actions_json, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?)",
        {id, input.value("projectId", ""), input.value("name", "Rule"),
         input.value("description", ""), input.value("enabled", true) ? 1 : 0,
         input.value("priority", 100), input.value("matchMode", "all"),
         parseConditions(input).dump(), parseActions(input).dump(), now, now});
    return getRule(id);
}

Json RuleEngine::updateRule(const std::string& id, const Json& input) {
    Json ex = getRule(id);
    if (ex.is_null()) return Json();
    DatabaseManager::instance().execute(
        "UPDATE rules SET project_id=?, name=?, description=?, enabled=?, priority=?, match_mode=?, "
        "conditions_json=?, actions_json=?, updated_at=? WHERE id=?",
        {input.value("projectId", ex.value("projectId", "")),
         input.value("name", ex.value("name", "")),
         input.value("description", ex.value("description", "")),
         input.value("enabled", ex.value("enabled", true)) ? 1 : 0,
         input.value("priority", ex.value("priority", 100)),
         input.value("matchMode", ex.value("matchMode", "all")),
         input.contains("conditions") ? input["conditions"].dump() : ex["conditions"].dump(),
         input.contains("actions") ? input["actions"].dump() : ex["actions"].dump(),
         iso8601Now(), id});
    return getRule(id);
}

bool RuleEngine::deleteRule(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM rules WHERE id=?", {id}) == 0;
}

static bool compareValues(const std::string& op, const std::string& actual, const std::string& expected) {
    if (op == "equals") return actual == expected;
    if (op == "not_equals") return actual != expected;
    if (op == "contains") return actual.find(expected) != std::string::npos;
    if (op == "not_contains") return actual.find(expected) == std::string::npos;
    if (op == "regex") {
        try { return std::regex_search(actual, std::regex(expected)); }
        catch (...) { return false; }
    }
    if (op == "gt" || op == "lt" || op == "gte" || op == "lte") {
        double a = 0, b = 0;
        try { a = std::stod(actual); b = std::stod(expected); } catch (...) { return false; }
        if (op == "gt") return a > b;
        if (op == "lt") return a < b;
        if (op == "gte") return a >= b;
        return a <= b;
    }
    if (op == "exists") return !actual.empty();
    return false;
}

bool RuleEngine::conditionMatches(const RuleCondition& c, RequestContext& ctx, const Json& body) {
    if (c.type == "path") return compareValues(c.op, ctx.path, c.value);
    if (c.type == "method") return compareValues(c.op, ctx.method, c.value);
    if (c.type == "model") return compareValues(c.op, ctx.model, c.value);
    if (c.type == "provider") return compareValues(c.op, ctx.providerId, c.value);
    if (c.type == "agent") return compareValues(c.op, ctx.agentSource, c.value);
    if (c.type == "stream") return compareValues(c.op, ctx.stream ? "true" : "false", c.value);
    if (c.type == "body_size") return compareValues(c.op, std::to_string(ctx.currentBody.size()), c.value);
    if (c.type == "system_prompt") return compareValues(c.op, ctx.parsed.systemPrompt, c.value);
    if (c.type == "keyword") {
        std::string all = ctx.currentBody;
        if (c.op == "contains") return all.find(c.value) != std::string::npos;
        return compareValues(c.op, all, c.value);
    }
    if (c.type == "user_prompt") {
        std::string userText;
        for (const auto& m : ctx.parsed.messages) if (m.role == "user") userText += m.content + "\n";
        return compareValues(c.op, userText, c.value);
    }
    if (c.type == "tool_name") {
        std::string names;
        for (const auto& t : ctx.parsed.tools) names += t.name + ",";
        return compareValues(c.op, names, c.value);
    }
    if (c.type == "json_path") {
        Json v = jsonValueAt(body, c.path);
        std::string s = v.is_string() ? v.get<std::string>() : v.dump();
        return compareValues(c.op, s, c.value);
    }
    if (c.type == "header") {
        std::string hv;
        for (const auto& kv : ctx.headers)
            if (toLower(kv.first) == toLower(c.path)) { hv = kv.second; break; }
        return compareValues(c.op, hv, c.value);
    }
    return false;
}

RuleEvaluation RuleEngine::evaluate(RequestContext& ctx, const std::string& projectId) {
    RuleEvaluation result;
    Json rules = listRules(projectId);
    Json body = parseJsonOrDefault(ctx.currentBody, Json::object());

    for (const auto& ruleJson : rules) {
        if (!ruleJson.value("enabled", true)) continue;
        Rule rule;
        rule.id = ruleJson.value("id", "");
        rule.name = ruleJson.value("name", "");
        rule.priority = ruleJson.value("priority", 100);
        rule.matchMode = ruleJson.value("matchMode", "all");
        for (const auto& c : ruleJson["conditions"]) {
            RuleCondition rc;
            rc.type = c.value("type", "");
            rc.op = c.value("op", "equals");
            rc.value = c.value("value", "");
            rc.path = c.value("path", "");
            rule.conditions.push_back(rc);
        }
        for (const auto& a : ruleJson["actions"]) {
            RuleAction ra;
            ra.type = a.value("type", "");
            ra.params = a.value("params", Json::object());
            rule.actions.push_back(ra);
        }
        if (rule.conditions.empty()) continue;

        int matchedCount = 0;
        for (auto& c : rule.conditions) {
            if (conditionMatches(c, ctx, body)) matchedCount++;
        }
        bool matched = (rule.matchMode == "any") ? matchedCount > 0 : matchedCount == (int)rule.conditions.size();
        logExecution(rule.id, ctx.id, matched, Json::array(), matched ? "matched" : "no-match");
        if (!matched) continue;

        // Apply actions in order
        Json actionsApplied = Json::array();
        for (const auto& a : rule.actions) {
            actionsApplied.push_back({{"type", a.type}, {"params", a.params}});
            if (a.type == "allow") { result.verdict = "allow"; }
            else if (a.type == "intercept") { result.verdict = "intercept"; }
            else if (a.type == "block") { result.verdict = "block"; }
            else if (a.type == "mock") { result.verdict = "mock"; }
            else if (a.type == "modify_model") {
                std::string newModel = a.params.value("model", "");
                if (!newModel.empty()) {
                    Json b = parseJsonOrDefault(ctx.currentBody, Json::object());
                    b["model"] = newModel;
                    ctx.currentBody = b.dump();
                    ctx.currentJson = b;
                    ctx.model = newModel;
                    ctx.modified = true;
                    body = b;
                }
                if (result.verdict.empty()) result.verdict = "modify";
            } else if (a.type == "modify_param") {
                Json b = parseJsonOrDefault(ctx.currentBody, Json::object());
                std::string path = a.params.value("path", "");
                if (!path.empty()) {
                    Json val = a.params.value("value", Json());
                    if (val.is_string()) {
                        // try parse string as number/bool
                        std::string s = val.get<std::string>();
                        try { val = std::stod(s); } catch (...) {}
                    }
                    jsonSetPath(b, path, val);
                    ctx.currentBody = b.dump();
                    ctx.currentJson = b;
                    ctx.modified = true;
                    body = b;
                }
                if (result.verdict.empty()) result.verdict = "modify";
            } else if (a.type == "modify_prompt") {
                Json b = parseJsonOrDefault(ctx.currentBody, Json::object());
                std::string find = a.params.value("find", "");
                std::string replace = a.params.value("replace", "");
                if (!find.empty()) {
                    std::string s = b.dump();
                    s = replaceAll(s, find, replace);
                    Json nb;
                    if (tryParseJson(s, nb)) {
                        ctx.currentBody = nb.dump();
                        ctx.currentJson = nb;
                        ctx.modified = true;
                        body = nb;
                    }
                }
                if (result.verdict.empty()) result.verdict = "modify";
            } else if (a.type == "add_tag") {
                std::string tag = a.params.value("tag", "");
                if (!tag.empty()) ctx.tags.push_back(tag);
            } else if (a.type == "notify") {
                EventBus::instance().publish("rule.notify", {{"requestId", ctx.id},
                                                             {"rule", rule.name},
                                                             {"message", a.params.value("message", "")}});
            }
        }
        logExecution(rule.id, ctx.id, true, actionsApplied, "applied:" + result.verdict);
        result.matched = true;
        result.ruleId = rule.id;
        result.ruleName = rule.name;
        result.actions = rule.actions;
        // First matching rule with a terminal verdict wins
        if (result.verdict == "block" || result.verdict == "mock" || result.verdict == "intercept") break;
    }
    return result;
}

Json RuleEngine::testRule(const Json& ruleJson, const Json& sampleBody, const std::string& path,
                          const std::string& method, const std::string& model) {
    auto ctx = RequestContext::create(method, path);
    ctx->currentBody = sampleBody.dump();
    ctx->model = model;
    ctx->parsed = RequestParser::parse(path, ctx->currentBody);
    Json matchedConditions = Json::array();
    int matchedCount = 0;
    for (const auto& cj : ruleJson.value("conditions", Json::array())) {
        RuleCondition rc;
        rc.type = cj.value("type", "");
        rc.op = cj.value("op", "equals");
        rc.value = cj.value("value", "");
        rc.path = cj.value("path", "");
        bool m = conditionMatches(rc, *ctx, sampleBody);
        matchedConditions.push_back({{"type", rc.type}, {"op", rc.op}, {"value", rc.value}, {"matched", m}});
        if (m) matchedCount++;
    }
    std::string mode = ruleJson.value("matchMode", "all");
    bool overall = (mode == "any") ? matchedCount > 0
                                    : (matchedCount == (int)ruleJson.value("conditions", Json::array()).size() && matchedCount > 0);
    return {{"matched", overall}, {"matchedCount", matchedCount}, {"conditions", matchedConditions}};
}

Json RuleEngine::simulate(const std::string& projectId, const Json& sampleBody, const std::string& path,
                          const std::string& method, const std::string& model) {
    auto ctx = RequestContext::create(method, path);
    ctx->currentBody = sampleBody.dump();
    ctx->model = model;
    ctx->parsed = RequestParser::parse(path, ctx->currentBody);
    Json rules = listRules(projectId);
    Json matchedRules = Json::array();
    for (const auto& rj : rules) {
        if (!rj.value("enabled", true)) continue;
        Json t = testRule(rj, sampleBody, path, method, model);
        if (t.value("matched", false)) {
            matchedRules.push_back({{"ruleId", rj.value("id", "")},
                                    {"name", rj.value("name", "")},
                                    {"priority", rj.value("priority", 100)},
                                    {"actions", rj.value("actions", Json::array())},
                                    {"conditions", t["conditions"]}});
        }
    }
    return {{"matched", matchedRules.size() > 0}, {"rules", matchedRules}};
}

void RuleEngine::logExecution(const std::string& ruleId, const std::string& requestId,
                              bool matched, const Json& actions, const std::string& result) {
    DatabaseManager::instance().execute(
        "INSERT INTO rule_execution_logs (id, rule_id, request_id, matched, actions_json, result, created_at) "
        "VALUES (?,?,?,?,?,?,?)",
        {generateId("rlog"), ruleId, requestId, matched ? 1 : 0, actions.dump(), result, iso8601Now()});
}

Json RuleEngine::listExecutionLogs(const std::string& requestId, int limit) {
    std::vector<Json> rows;
    if (requestId.empty())
        rows = DatabaseManager::instance().query(
            "SELECT * FROM rule_execution_logs ORDER BY created_at DESC LIMIT ?", {limit});
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM rule_execution_logs WHERE request_id=? ORDER BY created_at DESC LIMIT ?",
            {requestId, limit});
    Json out = Json::array();
    for (const auto& r : rows) {
        out.push_back({{"id", r.value("id", "")}, {"ruleId", r.value("rule_id", "")},
                       {"requestId", r.value("request_id", "")},
                       {"matched", r.value("matched", 0) != 0},
                       {"actions", parseJsonOrDefault(r.value("actions_json", "[]"), Json::array())},
                       {"result", r.value("result", "")}, {"createdAt", r.value("created_at", "")}});
    }
    return out;
}

} // namespace agentlens
