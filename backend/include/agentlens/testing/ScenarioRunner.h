#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Runs scenario-based regression tests. Each test case defines an input request,
// optional mock, and expectations (contains text, status, max latency, tool
// name...). Results are persisted in test_runs/test_results.
class ScenarioRunner {
public:
    static ScenarioRunner& instance();

    Json listScenarios(const std::string& projectId = "");
    Json getScenario(const std::string& id);
    Json createScenario(const Json& input);
    Json updateScenario(const std::string& id, const Json& input);
    bool deleteScenario(const std::string& id);

    Json listCases(const std::string& scenarioId);
    Json addCase(const std::string& scenarioId, const Json& input);
    bool deleteCase(const std::string& caseId);

    // Run a scenario; optionally force mock mode. Returns a run summary with
    // per-case results.
    Json runScenario(const std::string& scenarioId, const Json& options);

    Json listRuns(const std::string& scenarioId = "", int limit = 50);
    Json getRun(const std::string& runId);

private:
    ScenarioRunner() = default;
};

} // namespace agentlens
