#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <nlohmann/json.hpp>
#include "agentlens/proxy/RequestContext.h"

namespace agentlens {

using Json = nlohmann::json;

enum class InterceptionMode {
    Auto,        // forward everything
    ReviewAll,   // intercept every request for manual review
    Rules,       // rules engine decides
    Selective,   // selective based on filters
    Block,       // block all
    Mock         // respond with mock
};

std::string interceptionModeToString(InterceptionMode m);
InterceptionMode interceptionModeFromString(const std::string& s);

struct PendingInterception {
    std::shared_ptr<RequestContext> ctx;
    int64_t queuedAt = 0;
    int priority = 0;
    std::string reason;
};

// Queue of requests awaiting manual decision. Each request blocks its own
// worker thread on a condition variable; the proxy event loop is never blocked.
class InterceptionQueue {
public:
    static InterceptionQueue& instance();

    void setMode(InterceptionMode mode);
    InterceptionMode mode() const;

    // Enqueue a request and wait for a decision (or timeout). Returns decision
    // string: release | block | mock | reject | timeout.
    std::string waitForDecision(std::shared_ptr<RequestContext> ctx, int timeoutSeconds,
                                const std::string& timeoutPolicy, const std::string& reason);

    // Called by API when a human makes a decision.
    bool decide(const std::string& requestId, const std::string& decision,
                const std::string& body, const Json& mockResponse);

    Json listPending() const;
    int pendingCount() const;
    void cancelAll();

private:
    InterceptionQueue() = default;
    mutable std::mutex mu_;
    InterceptionMode mode_ = InterceptionMode::Auto;
    std::vector<PendingInterception> pending_;
    bool shuttingDown_ = false;
};

} // namespace agentlens
