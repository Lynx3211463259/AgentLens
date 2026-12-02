#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Runs concurrent load against the proxy pipeline and reports latency/throughput
// statistics. Requests are executed in-process through ProxyEngine::replay so no
// external network dependency is required beyond the configured upstream.
class StressTester {
public:
    static StressTester& instance();

    // options: { path, body, model, providerId, concurrency, total, useMock }
    // Returns: { total, success, failed, avgLatencyMs, p50, p90, p99, minLatency,
    //            maxLatency, throughputPerSec, errors: [...] }
    Json run(const Json& options);
};

} // namespace agentlens
