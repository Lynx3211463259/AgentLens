#pragma once
#include <string>
#include <vector>
#include <map>
#include <functional>
#include <atomic>
#include <memory>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

struct UpstreamRequest {
    std::string method = "POST";
    std::string url;                          // full URL
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    int timeoutMs = 60000;
    int connectTimeoutMs = 15000;
    std::string proxyUrl;                     // optional
    bool tlsVerify = true;
};

struct UpstreamResponse {
    int statusCode = 0;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;                          // full body (non-stream)
    std::string error;
    int64_t ttftMs = 0;                        // time to first byte/chunk
    int64_t totalMs = 0;
    bool aborted = false;
    std::string contentType;
    bool isStream = false;
    int chunkCount = 0;
};

// Streaming callback: called for each raw chunk. Return false to abort.
using ChunkCallback = std::function<bool(const char* data, size_t len)>;

class UpstreamClient {
public:
    static UpstreamClient& instance();

    // Perform a buffered (non-streaming) request.
    UpstreamResponse send(const UpstreamRequest& req, std::atomic<bool>* cancel = nullptr);

    // Perform a streaming request. onHeaders called after response headers are
    // available; onChunk called for every body chunk as it arrives.
    UpstreamResponse sendStream(
        const UpstreamRequest& req,
        std::function<void(int status, const std::vector<std::pair<std::string, std::string>>& headers)> onHeaders,
        ChunkCallback onChunk,
        std::atomic<bool>* cancel = nullptr);

    // Simple connectivity test to a base URL (GET baseUrl/models or HEAD).
    bool testConnection(const std::string& baseUrl, const std::string& apiKey,
                        const std::string& protocol, int timeoutMs,
                        std::string& outMessage, int& outStatus);

    // Exposed for proxy failover decisions: true when an HTTP status means the
    // request can safely be retried on another provider.
    static bool isRetryableStatus(int status);
};

} // namespace agentlens
