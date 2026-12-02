#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Build a text completion response body in the target protocol shape.
std::string buildTextResponse(const std::string& model, const std::string& text,
                              const std::string& protocol);

// Mock scenario resolution + fault injection. A scenario is an ordered list of
// steps; each request advances the scenario. Steps can match conditions.
class MockManager {
public:
    static MockManager& instance();

    // Global mock switch (also toggled via config).
    void setEnabled(bool on);
    bool enabled() const;

    // CRUD
    Json listScenarios(const std::string& projectId = "");
    Json getScenario(const std::string& id);
    Json createScenario(const Json& input);
    Json updateScenario(const std::string& id, const Json& input);
    bool deleteScenario(const std::string& id);
    void resetScenario(const std::string& id);

    Json listSteps(const std::string& scenarioId);
    Json addStep(const std::string& scenarioId, const Json& step);
    Json updateStep(const std::string& stepId, const Json& step);
    bool deleteStep(const std::string& stepId);

    // Build a mock response for a request. Returns a Json object:
    //   { matched: bool, statusCode, headers, body, delayMs, stream, finishReason, scenarioId, stepNo }
    Json resolveForRequest(const std::string& projectId, const std::string& bodyText,
                           const std::string& path, const std::string& model);

    // Explicit fault injection (independent of scenario): kind = http_error |
    // delay | disconnect | invalid_json | empty | timeout
    Json buildFault(const std::string& kind, const Json& params, const std::string& model,
                    const std::string& protocol);

    Json listExecutions(const std::string& scenarioId = "", int limit = 100);

private:
    MockManager() = default;
    Json scenarioToJson(const Json& row);
    Json stepToJson(const Json& row);
    bool stepMatches(const Json& matchJson, const std::string& bodyText, const std::string& path,
                     const std::string& model);
    mutable std::mutex mu_;
    bool enabled_ = false;
};

} // namespace agentlens
