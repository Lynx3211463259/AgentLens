#pragma once
#include <string>
#include <vector>
#include <set>
#include <nlohmann/json.hpp>
#include "agentlens/proxy/RequestContext.h"

namespace agentlens {

using Json = nlohmann::json;

struct ResponseRecord {
    std::string id;
    std::string requestId;
    std::string traceId;
    int statusCode = 0;
    Json headers = Json::array();
    std::string body;
    int bodySize = 0;
    Json usage = Json::object();
    std::string finishReason;
    std::string model;
    std::string providerId;
    int64_t ttftMs = 0;
    int64_t latencyMs = 0;
    bool stream = false;
    int chunkCount = 0;
    std::string error;
    bool injected = false;
    bool modified = false;
    std::string createdAt;
};

// Persistence layer for requests/responses/usage. All DB access is via
// DatabaseManager (thread-safe pool) so it never blocks the network loop in a
// way that would stall other requests.
class RequestStore {
public:
    static RequestStore& instance();

    void saveRequest(const RequestContext& ctx);
    void updateRequestState(const std::string& id, const std::string& state,
                            const std::string& forwardStatus = "", const std::string& error = "");
    // latencyMs < 0 means "leave latency unchanged".
    void updateRequestState(const std::string& id, const std::string& state,
                            const std::string& forwardStatus, const std::string& error,
                            int64_t latencyMs);
    void updateRequestBodies(const std::string& id, const std::string& body, bool modified);
    void addRequestVersion(const std::string& requestId, const std::string& body,
                           const std::string& note);

    std::string saveResponse(const ResponseRecord& r);
    void saveUsage(const std::string& requestId, const std::string& responseId,
                   const std::string& projectId, const std::string& providerId,
                   const std::string& model, const Json& tokens, const std::string& tokenSource,
                   double cost, const std::string& currency);

    Json getRequest(const std::string& id, bool includeBody = true);
    Json getRequestByField(const std::string& field, const std::string& value);
    Json getResponseForRequest(const std::string& requestId);
    Json getResponse(const std::string& id);
    Json listResponses(int limit, int offset);

    Json listRequests(const Json& filters);
    int countRequests(const Json& filters);
    // Full-text search. FTS5 is used when available; LIKE fallback otherwise.
    Json searchRequests(const Json& filters, int& total);
    bool deleteRequest(const std::string& id);
    int deleteRequestsOlderThan(const std::string& isoDate);
    int purgeAll();

    Json listRequestVersions(const std::string& requestId);
    Json listResponseVersions(const std::string& responseId);
    void addResponseVersion(const std::string& responseId, const std::string& body, const std::string& note);

    // Persist tool definitions/calls extracted from request/response.
    void saveToolDefinitions(const std::string& projectId, const std::string& requestId,
                             const std::vector<ToolDefinition>& tools);
    void saveToolCalls(const std::string& requestId, const std::string& responseId,
                       const std::string& traceId, const std::string& model,
                       const std::vector<ToolCallInfo>& calls);
    // Persist tool results (role=tool / tool_result blocks) for the tool view.
    void saveToolResults(const std::string& requestId,
                         const std::vector<MessageInfo>& messages);

    // Tags
    void addTagToRequest(const std::string& requestId, const std::string& tag);
    Json listTags();

private:
    RequestStore() = default;
    Json rowToRequest(const Json& row, bool includeBody);
    Json rowToResponse(const Json& row);
    std::string buildFilterWhere(const Json& filters, std::vector<Json>& params);
};

} // namespace agentlens
