#pragma once
#include <string>
#include <vector>
#include <mutex>
#include "agentlens/core/BackgroundService.h"
#include "agentlens/core/Scheduler.h"

namespace agentlens {

using Json = nlohmann::json;

// Periodically probes enabled providers and records their health. Providers in
// cooldown are skipped until the cooldown elapses; a recovery probe clears the
// failure streak. Health rows are consumed by ProxyEngine failover and the API.
class HealthMonitor : public BackgroundService {
public:
    static HealthMonitor& instance();

    std::string name() const override { return "health"; }
    void start() override;
    void stop() override;
    void registerJobs();

    // Probe one provider immediately; returns the health row.
    Json probeNow(const std::string& providerId);
    // Probe all enabled providers (used by the ticker and tests).
    void probeAll();

    // Mark an upstream failure/success from the proxy path.
    void recordFailure(const std::string& providerId, const std::string& error);
    void recordSuccess(const std::string& providerId);

    bool isAvailable(const std::string& providerId) const;

private:
    HealthMonitor() = default;
    int periodicJob_ = 0;
    mutable std::mutex mu_;
};

} // namespace agentlens
