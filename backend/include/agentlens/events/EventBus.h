#pragma once
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <deque>
#include <thread>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// In-process event bus. Supports:
//  - synchronous in-process listeners (C++ callbacks)
//  - asynchronous listeners (queued to a background dispatcher so slow
//    consumers never block the publishing thread)
//  - SSE subscribers (each subscriber owns an independent queue drained by its
//    HTTP handler)
//  - a small replay buffer for reconnecting clients
class EventBus {
public:
    using Listener = std::function<void(const std::string& kind, const Json& data)>;
    using SubscriberId = uint64_t;

    static EventBus& instance();

    // Registers a listener invoked synchronously on the publishing thread.
    // Use only for cheap, non-blocking work.
    int addListener(Listener l);

    // Registers a listener invoked asynchronously by the dispatcher thread.
    // Safe for slow work (DB writes, export, notifications).
    int addAsyncListener(Listener l);

    // Publish an event. Assigns a monotonically increasing id.
    void publish(const std::string& kind, const Json& data);

    // SSE subscription: returns a unique id; caller drains via drain().
    SubscriberId subscribe();
    void unsubscribe(SubscriberId id);

    struct Event {
        uint64_t id;
        std::string kind;
        Json data;
        std::string created_at;
    };

    // Returns events with id > lastId for this subscriber. Blocks up to
    // timeoutMs if nothing new. Each subscriber has an independent queue so
    // concurrent subscribers never steal each other's events.
    std::vector<Event> drain(SubscriberId id, uint64_t& lastId, int timeoutMs = 0);

    uint64_t latestId() const;
    std::vector<Event> recent(size_t maxCount) const;

    // Format an event as an SSE frame.
    static std::string toSse(const Event& e);

    // Stop the async dispatcher (called at shutdown). Safe to call once.
    void shutdown();

private:
    EventBus() = default;
    ~EventBus();
    void ensureDispatcher();

    mutable std::mutex mu_;
    std::condition_variable cv_;        // per-subscriber drain waiters
    std::condition_variable asyncCv_;   // async dispatcher wakeup

    std::vector<Listener> listeners_;   // sync listeners (index-based ids)
    std::vector<Listener> asyncListeners_;

    // Each subscriber id maps to its own pending-event queue.
    std::map<SubscriberId, std::deque<Event>> subQueues_;
    SubscriberId nextSubId_ = 1;

    std::deque<Event> buffer_; // ring buffer for reconnect / recent()
    uint64_t nextId_ = 1;

    // Async dispatch queue (kind,data copies awaiting background delivery).
    std::deque<std::pair<std::string, Json>> asyncQueue_;
    std::thread dispatcher_;
    bool asyncRunning_ = false;
    bool shuttingDown_ = false;

    static const size_t kBufferMax = 500;
    static const size_t kSubQueueMax = 1000;
};

} // namespace agentlens
