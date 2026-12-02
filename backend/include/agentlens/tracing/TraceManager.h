#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Builds traces from request lifecycle events. A trace groups related requests
// (e.g. a single agent turn that triggers multiple tool round-trips) sharing a
// trace id. Spans are derived from requests; events from recorded lifecycle
// transitions.
class TraceManager {
public:
    static TraceManager& instance();

    // Called when a request is captured; ensures a trace row exists and records
    // the request as a span.
    void recordRequestSpan(const std::string& traceId, const std::string& requestId,
                           const std::string& parentSpanId, const std::string& spanId,
                           const std::string& name, int64_t startMs, int64_t endMs,
                           const std::string& status, const Json& attributes);

    void recordEvent(const std::string& traceId, const std::string& spanId,
                     const std::string& kind, const Json& data);

    Json listTraces(const Json& filters);
    Json getTrace(const std::string& traceId);
    Json getTraceByRequest(const std::string& requestId);

private:
    TraceManager() = default;
    void ensureTrace(const std::string& traceId, const std::string& rootRequestId);
};

} // namespace agentlens
