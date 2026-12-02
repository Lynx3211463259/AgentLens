#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "agentlens/core/BackgroundService.h"

namespace agentlens {

using Json = nlohmann::json;

// Exports completed request spans over OTLP/HTTP JSON from a background thread.
// Request handlers only enqueue a lightweight row; network I/O never runs on
// the proxy thread. Failed batches are retried with exponential backoff.
class OtlpExporter : public BackgroundService {
public:
    static OtlpExporter& instance();

    std::string name() const override;
    void start() override;
    void stop() override;

    // Enqueue a completed request. Cheap enough to call from an EventBus
    // listener; no network or heavy DB work happens here.
    void enqueue(const std::string& requestId, const Json& event = Json::object());

    // Process one batch synchronously. Returns the number of rows attempted.
    int flushOnce();

    // Send a minimal OTLP payload to the configured endpoint to verify
    // connectivity. Does not enqueue or modify the export queue.
    Json testEndpoint();

    // Build the OTLP/HTTP JSON traces payload for a set of request ids. Pure
    // function over storage so it can be unit-tested without a collector.
    static Json buildPayload(const std::vector<std::string>& requestIds,
                             const std::string& serviceName = "agentlens");

    Json status() const;

private:
    OtlpExporter() = default;
    void loop();

    std::thread worker_;
    std::mutex mu_;
    mutable std::mutex lastErrorMu_;
    std::condition_variable cv_;
    std::atomic<bool> running_{false};
    std::atomic<int64_t> lastExportMs_{0};
    std::atomic<int> queuedCount_{0};
    std::string lastError_;
};

} // namespace agentlens
