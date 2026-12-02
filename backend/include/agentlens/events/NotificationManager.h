#pragma once
#include <string>
#include <mutex>
#include <unordered_map>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Shared notification publisher. Writes a row to the `notifications` table and
// publishes a "notification.created" event on the EventBus so live SSE clients
// (and the notification centre UI) update immediately. Internal subsystems
// (proxy, replay, health, budget, scheduler) call this directly instead of
// going through the HTTP API.
class NotificationManager {
public:
    static NotificationManager& instance();

    // Publishes a notification. Returns the new notification id ("" on failure).
    std::string publish(const std::string& category, const std::string& priority,
                        const std::string& title, const std::string& body,
                        const std::string& relatedType = "", const std::string& relatedId = "");

    // Publishes unless an identical `dedupeKey` fired within `ttlSeconds`.
    // Returns "" when suppressed by the TTL window.
    std::string publishDeduped(const std::string& dedupeKey, int ttlSeconds,
                               const std::string& category, const std::string& priority,
                               const std::string& title, const std::string& body,
                               const std::string& relatedType = "",
                               const std::string& relatedId = "");

private:
    NotificationManager() = default;
    std::mutex mu_;
    std::unordered_map<std::string, int64_t> lastFired_; // dedupe key -> epoch ms
};

} // namespace agentlens
