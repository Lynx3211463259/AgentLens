#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/network/UpstreamClient.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"

#include <algorithm>

namespace agentlens {

HealthMonitor& HealthMonitor::instance() {
    static HealthMonitor inst;
    return inst;
}

void HealthMonitor::start() {}

void HealthMonitor::stop() {}

void HealthMonitor::registerJobs() {
    if (periodicJob_ != 0) return;
    int interval = ConfigManager::instance().getInt("health.checkIntervalSeconds", 60);
    if (interval < 10) interval = 10;
    periodicJob_ = Scheduler::instance().addPeriodicJob(
        "health", std::chrono::seconds(interval), [this]() {
            if (ConfigManager::instance().getBool("health.enabled", true)) probeAll();
        });
}

Json HealthMonitor::probeNow(const std::string& providerId) {
    Json p = ProviderManager::instance().getProvider(providerId);
    if (p.is_null()) return Json();
    std::string key;
    ProviderManager::instance().getDecryptedKey(providerId, key);
    std::string msg;
    int status = 0;
    bool ok = UpstreamClient::instance().testConnection(
        p.value("baseUrl", ""), key, p.value("protocol", "openai_chat"),
        p.value("timeoutMs", 10000), msg, status);
    if (ok) recordSuccess(providerId);
    else recordFailure(providerId, msg.empty() ? "probe failed" : msg);
    return DatabaseManager::instance().queryOne(
        "SELECT * FROM provider_health WHERE provider_id=?", {providerId});
}

void HealthMonitor::probeAll() {
    if (!DatabaseManager::instance().isOpen()) return;
    auto providers = DatabaseManager::instance().query(
        "SELECT id FROM providers WHERE enabled=1");
    int maxProbes = ConfigManager::instance().getInt("health.maxProbesPerTick", 50);
    for (const auto& row : providers) {
        if (maxProbes-- <= 0) break;
        probeNow(row.value("id", ""));
    }
}

void HealthMonitor::recordFailure(const std::string& providerId, const std::string& error) {
    if (providerId.empty() || !DatabaseManager::instance().isOpen()) return;
    std::lock_guard<std::mutex> lk(mu_);
    auto row = DatabaseManager::instance().queryOne(
        "SELECT * FROM provider_health WHERE provider_id=?", {providerId});
    int failures = row.is_null() ? 1 : row.value("consecutive_failures", 0) + 1;
    int threshold = ConfigManager::instance().getInt("health.failureThreshold", 3);
    int cooldown = ConfigManager::instance().getInt("health.cooldownSeconds", 300);
    std::string status = (failures >= threshold) ? "unhealthy" : "degraded";
    std::string now = iso8601Now();
    std::string until = (failures >= threshold) ? iso8601(nowMillis() + (int64_t)cooldown * 1000) : "";
    DatabaseManager::instance().execute(
        "INSERT INTO provider_health (provider_id,status,consecutive_failures,last_check_at,last_error,cooldown_until) "
        "VALUES (?,?,?,?,?,?) ON CONFLICT(provider_id) DO UPDATE SET status=excluded.status, "
        "consecutive_failures=excluded.consecutive_failures, last_check_at=excluded.last_check_at, "
        "last_error=excluded.last_error, cooldown_until=excluded.cooldown_until",
        {providerId, status, failures, now, error, until});
    if (failures == threshold) {
        NotificationManager::instance().publishDeduped(
            "health:" + providerId, cooldown, "health", "high",
            "Provider unhealthy: " + providerId, error, "provider", providerId);
        Logger::instance().warn("health", "Provider " + providerId + " marked unhealthy: " + error);
    }
}

void HealthMonitor::recordSuccess(const std::string& providerId) {
    if (providerId.empty() || !DatabaseManager::instance().isOpen()) return;
    std::lock_guard<std::mutex> lk(mu_);
    DatabaseManager::instance().execute(
        "INSERT INTO provider_health (provider_id,status,consecutive_failures,last_check_at,last_error,cooldown_until) "
        "VALUES (?,'healthy',0,?,'','') ON CONFLICT(provider_id) DO UPDATE SET status='healthy', "
        "consecutive_failures=0, last_check_at=excluded.last_check_at, last_error='', cooldown_until=''",
        {providerId, iso8601Now()});
}

bool HealthMonitor::isAvailable(const std::string& providerId) const {
    if (providerId.empty()) return true;
    if (!ConfigManager::instance().getBool("health.failoverEnabled", true)) return true;
    auto row = DatabaseManager::instance().queryOne(
        "SELECT status, cooldown_until FROM provider_health WHERE provider_id=?", {providerId});
    if (row.is_null()) return true;
    std::string status = row.value("status", "unknown");
    if (status != "unhealthy") return true;
    std::string until = row.value("cooldown_until", "");
    if (until.empty()) return false;
    return parseIso8601(until) <= nowMillis();
}

} // namespace agentlens
