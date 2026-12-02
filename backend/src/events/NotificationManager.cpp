#include "agentlens/events/NotificationManager.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/core/Logger.h"

namespace agentlens {

NotificationManager& NotificationManager::instance() {
    static NotificationManager inst;
    return inst;
}

std::string NotificationManager::publish(const std::string& category, const std::string& priority,
                                         const std::string& title, const std::string& body,
                                         const std::string& relatedType,
                                         const std::string& relatedId) {
    std::string id = generateId("notif");
    std::string createdAt = iso8601Now();
    int rc = DatabaseManager::instance().execute(
        "INSERT INTO notifications (id, category, priority, title, body, related_type, related_id, "
        "read, created_at) VALUES (?,?,?,?,?,?,?,?,?)",
        {id, category, priority, title, body, relatedType, relatedId, 0, createdAt});
    if (rc != 0) {
        Logger::instance().warn("notify", "failed to persist notification: " + title);
        return "";
    }
    Json ev{{"id", id}, {"category", category}, {"priority", priority}, {"title", title},
            {"body", body}, {"relatedType", relatedType}, {"relatedId", relatedId},
            {"createdAt", createdAt}};
    EventBus::instance().publish("notification.created", ev);
    return id;
}

std::string NotificationManager::publishDeduped(const std::string& dedupeKey, int ttlSeconds,
                                                const std::string& category,
                                                const std::string& priority,
                                                const std::string& title, const std::string& body,
                                                const std::string& relatedType,
                                                const std::string& relatedId) {
    int64_t now = nowMillis();
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = lastFired_.find(dedupeKey);
        if (it != lastFired_.end() && now - it->second < (int64_t)ttlSeconds * 1000) {
            return "";
        }
        lastFired_[dedupeKey] = now;
    }
    return publish(category, priority, title, body, relatedType, relatedId);
}

} // namespace agentlens
