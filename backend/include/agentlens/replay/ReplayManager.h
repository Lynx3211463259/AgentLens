#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Replays stored requests, optionally changing model/provider/body, and records
// the new request/response plus a diff against the original response.
class ReplayManager {
public:
    static ReplayManager& instance();

    // Replay a single stored request. Returns a result object:
    //   { requestId, responseId, statusCode, latencyMs, ttftMs, model, outputText,
    //     usage, cost, diff, error }
    Json replayRequest(const std::string& sourceRequestId, const Json& options);

    // Replay a batch of stored requests (optionally filtered). Returns job summary.
    Json replayBatch(const Json& options);

    // Internal worker entry: execute a batch into an already-created job row.
    Json replayBatchInto(const Json& options, const std::string& jobId);

    // Jobs
    Json listJobs(int limit = 50, int offset = 0);
    Json getJob(const std::string& jobId);

    // Compare two response bodies textually + structurally.
    static Json diffResponses(const std::string& before, const std::string& after);

private:
    ReplayManager() = default;
};

} // namespace agentlens
