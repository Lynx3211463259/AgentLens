#include "agentlens/events/EventBus.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/core/Logger.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace agentlens {

EventBus& EventBus::instance() {
    static EventBus inst;
    return inst;
}

EventBus::~EventBus() {
    // Ensure the dispatcher thread is joined if the process is tearing down.
    shutdown();
}

int EventBus::addListener(Listener l) {
    std::lock_guard<std::mutex> lk(mu_);
    listeners_.push_back(std::move(l));
    return (int)listeners_.size() - 1;
}

int EventBus::addAsyncListener(Listener l) {
    std::lock_guard<std::mutex> lk(mu_);
    asyncListeners_.push_back(std::move(l));
    ensureDispatcher();
    return (int)asyncListeners_.size() - 1;
}

void EventBus::ensureDispatcher() {
    // Caller must hold mu_.
    if (asyncRunning_) return;
    asyncRunning_ = true;
    dispatcher_ = std::thread([this]() {
        for (;;) {
            std::pair<std::string, Json> item;
            std::vector<Listener> listeners;
            {
                std::unique_lock<std::mutex> lk(mu_);
                asyncCv_.wait(lk, [this] { return shuttingDown_ || !asyncQueue_.empty(); });
                if (shuttingDown_ && asyncQueue_.empty()) break;
                if (asyncQueue_.empty()) continue;
                item = std::move(asyncQueue_.front());
                asyncQueue_.pop_front();
                listeners = asyncListeners_;
            }
            for (auto& l : listeners) {
                try { l(item.first, item.second); }
                catch (const std::exception& ex) {
                    Logger::instance().warn("events", std::string("async listener threw: ") + ex.what());
                }
            }
        }
    });
}

void EventBus::publish(const std::string& kind, const Json& data) {
    std::vector<Listener> listeners;
    Event ev;
    {
        std::lock_guard<std::mutex> lk(mu_);
        ev.id = nextId_++;
        ev.kind = kind;
        ev.data = data;
        ev.created_at = iso8601Now();
        buffer_.push_back(ev);
        while (buffer_.size() > kBufferMax) buffer_.pop_front();

        // Fan out to every subscriber's independent queue.
        for (auto& kv : subQueues_) {
            kv.second.push_back(ev);
            while (kv.second.size() > kSubQueueMax) kv.second.pop_front();
        }
        listeners = listeners_;

        // Enqueue for async listeners.
        if (!asyncListeners_.empty()) {
            asyncQueue_.emplace_back(kind, data);
            ensureDispatcher();
        }
        cv_.notify_all();
        asyncCv_.notify_one();
    }
    for (auto& l : listeners) {
        try { l(kind, data); }
        catch (const std::exception& ex) {
            Logger::instance().warn("events", std::string("listener threw: ") + ex.what());
        }
    }
}

EventBus::SubscriberId EventBus::subscribe() {
    std::lock_guard<std::mutex> lk(mu_);
    SubscriberId id = nextSubId_++;
    subQueues_[id]; // start empty
    return id;
}

void EventBus::unsubscribe(SubscriberId id) {
    std::lock_guard<std::mutex> lk(mu_);
    subQueues_.erase(id);
    cv_.notify_all();
}

uint64_t EventBus::latestId() const {
    std::lock_guard<std::mutex> lk(mu_);
    return nextId_ - 1;
}

std::vector<EventBus::Event> EventBus::recent(size_t maxCount) const {
    std::lock_guard<std::mutex> lk(mu_);
    size_t n = std::min(maxCount, buffer_.size());
    return std::vector<Event>(buffer_.end() - n, buffer_.end());
}

std::vector<EventBus::Event> EventBus::drain(SubscriberId id, uint64_t& lastId, int timeoutMs) {
    std::unique_lock<std::mutex> lk(mu_);
    auto collect = [&]() {
        std::vector<Event> out;
        auto it = subQueues_.find(id);
        if (it == subQueues_.end()) return out;
        auto& q = it->second;
        while (!q.empty() && q.front().id <= lastId) q.pop_front();
        for (const auto& e : q) {
            if (e.id > lastId) out.push_back(e);
        }
        if (!out.empty()) lastId = out.back().id;
        q.clear();
        return out;
    };
    if (timeoutMs > 0) {
        cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] {
            auto it = subQueues_.find(id);
            if (it == subQueues_.end()) return true;
            return !it->second.empty() && it->second.back().id > lastId;
        });
    }
    return collect();
}

void EventBus::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shuttingDown_) return;
        shuttingDown_ = true;
    }
    asyncCv_.notify_all();
    cv_.notify_all();
    if (dispatcher_.joinable()) dispatcher_.join();
}

std::string EventBus::toSse(const Event& e) {
    std::string frame;
    frame += "id: " + std::to_string(e.id) + "\n";
    frame += "event: " + e.kind + "\n";
    frame += "data: " + e.data.dump() + "\n\n";
    return frame;
}

} // namespace agentlens
