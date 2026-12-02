#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <nlohmann/json.hpp>
#include "agentlens/parser/RequestParser.h"
#include "agentlens/provider/ProviderManager.h"

namespace agentlens {

using Json = nlohmann::json;

enum class RequestState {
    Received,
    Parsing,
    Validating,
    WaitingForRules,
    Blocked,
    WaitingForUser,
    Modified,
    Released,
    Forwarding,
    ReceivingResponse,
    ProcessingResponse,
    WaitingForResponseReview,
    ReturningToAgent,
    Completed,
    Failed,
    Cancelled,
    Timeout,
    Mocked,
    Rejected,
    StreamInterrupted
};

std::string stateToString(RequestState s);
RequestState stateFromString(const std::string& s);

// Captures everything known about a proxied request and tracks its lifecycle.
class RequestContext {
public:
    std::string id;
    std::string projectId;
    std::string traceId;
    std::string spanId;
    std::string parentSpanId;
    std::string sessionId;
    std::string taskId;
    std::string agentSource;
    std::string method;
    std::string path;
    std::string protocol;
    std::string providerId;
    std::string model;
    std::string localKeyId;
    bool stream = false;

    std::vector<std::pair<std::string, std::string>> headers;
    std::string originalBody;
    std::string currentBody;   // possibly modified
    Json originalJson = Json::object();
    Json currentJson = Json::object();

    ParsedRequest parsed;

    RequestState state = RequestState::Received;
    std::string forwardStatus;
    bool intercepted = false;
    bool modified = false;
    bool mocked = false;
    bool replayed = false;
    std::string replayOf;
    std::string error;
    std::string note;
    std::string captureMode = "full";
    std::vector<std::string> tags;

    int64_t createdAt = 0;
    int64_t updatedAt = 0;
    int64_t forwardedAt = 0;
    int64_t completedAt = 0;
    int64_t latencyMs = 0;

    // Interception coordination
    std::mutex waitMu;
    std::condition_variable waitCv;
    bool decisionReady = false;
    std::string decision;          // release, block, mock, reject
    std::string decisionBody;      // modified body if release-with-edit
    Json decisionResponse;         // mock/injected response
    int64_t interceptedAt = 0;

    // Cancellation for upstream
    std::shared_ptr<std::atomic<bool>> cancelFlag;

    void setState(RequestState s);
    void recordEvent(const std::string& kind, const Json& data);

    Json toJson(bool includeBody = true) const;
    std::string stateName() const { return stateToString(state); }

    static std::shared_ptr<RequestContext> create(const std::string& method, const std::string& path);
};

} // namespace agentlens
