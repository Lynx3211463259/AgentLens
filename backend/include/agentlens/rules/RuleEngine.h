#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "agentlens/proxy/RequestContext.h"

namespace agentlens {

using Json = nlohmann::json;

struct RuleCondition {
    std::string type;    // path, method, model, provider, agent, keyword, system_prompt,
                         // user_prompt, tool_name, body_size, stream, json_path, status, header
    std::string op;      // equals, not_equals, contains, not_contains, regex, gt, lt, gte, lte, exists
    std::string value;
    std::string path;    // for json_path
};

struct RuleAction {
    std::string type;    // allow, intercept, block, modify_model, modify_param, modify_prompt,
                         // replace_response, mock, delay, add_tag, notify
    Json params = Json::object();
};

struct Rule {
    std::string id;
    std::string projectId;
    std::string name;
    std::string description;
    bool enabled = true;
    int priority = 100;
    std::string matchMode = "all"; // all | any
    std::vector<RuleCondition> conditions;
    std::vector<RuleAction> actions;
};

struct RuleEvaluation {
    bool matched = false;
    std::string ruleId;
    std::string ruleName;
    std::vector<RuleAction> actions;
    std::string verdict;   // allow | intercept | block | modify | mock | none
};

class RuleEngine {
public:
    static RuleEngine& instance();

    // CRUD
    Json listRules(const std::string& projectId = "");
    Json getRule(const std::string& id);
    Json createRule(const Json& input);
    Json updateRule(const std::string& id, const Json& input);
    bool deleteRule(const std::string& id);

    // Evaluate all enabled rules against a request context (sorted by priority).
    // Applies modification actions to ctx->currentBody as needed.
    RuleEvaluation evaluate(RequestContext& ctx, const std::string& projectId);

    // Test a rule against a sample body without side effects.
    Json testRule(const Json& ruleJson, const Json& sampleBody, const std::string& path,
                  const std::string& method, const std::string& model);

    // Simulate: return the list of rules that would match (no action applied).
    Json simulate(const std::string& projectId, const Json& sampleBody, const std::string& path,
                  const std::string& method, const std::string& model);

    Json listExecutionLogs(const std::string& requestId = "", int limit = 100);

private:
    RuleEngine() = default;
    bool conditionMatches(const RuleCondition& c, RequestContext& ctx, const Json& body);
    Json ruleToJson(const Json& row);
    void logExecution(const std::string& ruleId, const std::string& requestId,
                      bool matched, const Json& actions, const std::string& result);
};

} // namespace agentlens
