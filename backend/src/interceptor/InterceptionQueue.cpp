#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/core/Logger.h"
#include "agentlens/storage/DatabaseManager.h"

#include <algorithm>
#include <chrono>

namespace agentlens {

namespace {

bool isValidDecision(const std::string& decision) {
    return decision == "release" || decision == "block" ||
           decision == "mock" || decision == "reject" || decision == "auto";
}

void persistSnapshot(const std::string& requestId, const std::string& status,
                     const std::string& decision, const std::string& reason,
                     const Json& payload) {
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO interception_events (id, request_id, status, decision, reason, payload_json, queued_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
        "status=excluded.status, decision=excluded.decision, updated_at=excluded.updated_at",
        {"iev_" + requestId, requestId, status, decision, reason, payload.dump(), now, now});
}

void finishSnapshot(const std::string& requestId, const std::string& status,
                    const std::string& decision) {
    DatabaseManager::instance().execute(
        "UPDATE interception_events SET status=?, decision=?, updated_at=? WHERE request_id=?",
        {status, decision, iso8601Now(), requestId});
}

} // namespace

std::string interceptionModeToString(InterceptionMode m) {
    switch (m) {
        case InterceptionMode::Auto: return "auto";
        case InterceptionMode::ReviewAll: return "review_all";
        case InterceptionMode::Rules: return "rules";
        case InterceptionMode::Selective: return "selective";
        case InterceptionMode::Block: return "block";
        case InterceptionMode::Mock: return "mock";
    }
    return "auto";
}

InterceptionMode interceptionModeFromString(const std::string& s) {
    if (s == "review_all") return InterceptionMode::ReviewAll;
    if (s == "rules") return InterceptionMode::Rules;
    if (s == "selective") return InterceptionMode::Selective;
    if (s == "block") return InterceptionMode::Block;
    if (s == "mock") return InterceptionMode::Mock;
    return InterceptionMode::Auto;
}

InterceptionQueue& InterceptionQueue::instance() {
    static InterceptionQueue inst;
    return inst;
}

void InterceptionQueue::setMode(InterceptionMode mode) {
    std::lock_guard<std::mutex> lk(mu_);
    mode_ = mode;
    Json ev; ev["mode"] = interceptionModeToString(mode);
    EventBus::instance().publish("interception.mode", ev);
}

InterceptionMode InterceptionQueue::mode() const {
    std::lock_guard<std::mutex> lk(mu_);
    return mode_;
}

std::string InterceptionQueue::waitForDecision(std::shared_ptr<RequestContext> ctx,
                                               int timeoutSeconds,
                                               const std::string& timeoutPolicy,
                                               const std::string& reason) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shuttingDown_) return "block";
        PendingInterception pi;
        pi.ctx = ctx;
        pi.queuedAt = nowMillis();
        pi.reason = reason;
        pending_.push_back(pi);
    }
    ctx->intercepted = true;
    ctx->interceptedAt = nowMillis();
    ctx->setState(RequestState::WaitingForUser);

    Json snapshot;
    snapshot["model"] = ctx->model;
    snapshot["path"] = ctx->path;
    snapshot["agentSource"] = ctx->agentSource;
    snapshot["body"] = ctx->currentBody;
    snapshot["reason"] = reason;
    snapshot["queuedAt"] = iso8601(ctx->createdAt);
    persistSnapshot(ctx->id, "pending", "", reason, snapshot);

    {
        Json ev;
        ev["requestId"] = ctx->id;
        ev["reason"] = reason;
        ev["model"] = ctx->model;
        ev["path"] = ctx->path;
        ev["agentSource"] = ctx->agentSource;
        ev["arrivedAt"] = iso8601(ctx->createdAt);
        EventBus::instance().publish("interception.new", ev);
    }
    Logger::instance().info("interceptor", "Request " + ctx->id + " intercepted: " + reason);

    std::string decision;
    {
        std::unique_lock<std::mutex> lk(ctx->waitMu);
        bool ready = ctx->waitCv.wait_for(lk, std::chrono::seconds(timeoutSeconds < 0 ? 3600 : timeoutSeconds),
                                          [&] { return ctx->decisionReady || shuttingDown_; });
        if (ready && ctx->decisionReady) {
            decision = ctx->decision;
        } else if (shuttingDown_) {
            decision = "block";
        } else {
            // timeout
            decision = timeoutPolicy.empty() ? "release" : timeoutPolicy;
            if (decision == "release" || decision == "auto") {
                ctx->decision = "release";
            }
            ctx->decisionReady = true;
            ctx->setState(RequestState::Timeout);
        }
    }

    // Remove from pending queue
    {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                       [&](const PendingInterception& p) { return p.ctx->id == ctx->id; }),
                       pending_.end());
    }
    finishSnapshot(ctx->id, "decided", decision);
    Json ev;
    ev["requestId"] = ctx->id;
    ev["decision"] = decision;
    EventBus::instance().publish("interception.decided", ev);
    Logger::instance().info("interceptor", "Request " + ctx->id + " decision: " + decision);
    return decision;
}

bool InterceptionQueue::decide(const std::string& requestId, const std::string& decision,
                               const std::string& body, const Json& mockResponse) {
    std::shared_ptr<RequestContext> target;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& p : pending_) {
            if (p.ctx->id == requestId) { target = p.ctx; break; }
        }
    }
    if (!target) return false;
    if (!isValidDecision(decision)) return false;
    {
        std::lock_guard<std::mutex> lk(target->waitMu);
        target->decision = decision;
        target->decisionBody = body;
        target->decisionResponse = mockResponse;
        if (!body.empty() && body != target->currentBody) {
            target->currentBody = body;
            target->modified = true;
        }
        target->decisionReady = true;
    }
    target->waitCv.notify_all();
    return true;
}

Json InterceptionQueue::listPending() const {
    std::lock_guard<std::mutex> lk(mu_);
    Json out = Json::array();
    for (const auto& p : pending_) {
        Json j = p.ctx->toJson(false);
        j["queuedAt"] = iso8601(p.queuedAt);
        j["waitingMs"] = nowMillis() - p.queuedAt;
        j["reason"] = p.reason;
        out.push_back(j);
    }
    return out;
}

int InterceptionQueue::pendingCount() const {
    std::lock_guard<std::mutex> lk(mu_);
    return (int)pending_.size();
}

void InterceptionQueue::cancelAll() {
    std::vector<std::shared_ptr<RequestContext>> all;
    {
        std::lock_guard<std::mutex> lk(mu_);
        shuttingDown_ = true;
        for (auto& p : pending_) all.push_back(p.ctx);
    }
    for (auto& ctx : all) {
        {
            std::lock_guard<std::mutex> lk(ctx->waitMu);
            ctx->decision = "block";
            ctx->decisionReady = true;
        }
        finishSnapshot(ctx->id, "cancelled", "block");
        ctx->waitCv.notify_all();
    }
}

} // namespace agentlens
