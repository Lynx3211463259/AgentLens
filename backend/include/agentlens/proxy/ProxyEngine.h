#pragma once
#include <string>
#include <memory>
#include <atomic>
#include <nlohmann/json.hpp>
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/storage/RequestStore.h"

namespace agentlens {

using Json = nlohmann::json;

// Result returned to the HTTP layer after processing.
struct ProxyResult {
    int statusCode = 200;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    bool stream = false;
    bool aborted = false;
    std::string error;
};

// Core processing engine: takes a captured request context (already parsed by
// the HTTP layer) and drives it through rules -> interception -> mock -> upstream
// -> response interception -> persistence. Supports streaming pass-through.
class ProxyEngine {
public:
    static ProxyEngine& instance();

    // Process a fully captured request. For streaming requests, onChunk is used
    // to push raw SSE chunks to the client in real time; it may be empty for
    // buffered mode. `protocol` is the detected/explicit protocol.
    ProxyResult process(std::shared_ptr<RequestContext> ctx, bool streamClient,
                        std::function<void(const char*, size_t)> onChunk);

    // Replay/send path used by replay & experiments: build a request from a
    // stored body and send it upstream (optionally with a chosen model/provider).
    struct ReplayOptions {
        std::string modelOverride;
        std::string providerIdOverride;
        std::string bodyOverride;
        bool stream = false;
        bool saveResult = true;
        std::string projectId;
        std::string replayOfRequestId;
        std::string experimentId;
        std::string groupId;
        bool forceMock = false;
    };
    ProxyResult replay(const std::string& path, const std::string& body,
                       const ReplayOptions& opts, Json& outResponseMeta);

private:
    ProxyEngine() = default;

    // Returns false if the request should be rejected with the given result.
    bool runInterceptionAndRules(std::shared_ptr<RequestContext> ctx, ProxyResult& earlyOut);
    static std::string stripVersionPrefix(const std::string& path, const std::string& baseUrl);
    ProxyResult buildMockResult(const Json& mockSpec, const std::string& protocol,
                                const std::string& model);
    void persistResponse(std::shared_ptr<RequestContext> ctx, const ResponseRecord& rec,
                         const ParsedResponse& parsed);
};

} // namespace agentlens
