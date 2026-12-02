#include "agentlens/proxy/RequestContext.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/security/SensitiveFilter.h"

namespace agentlens {

std::string stateToString(RequestState s) {
    switch (s) {
        case RequestState::Received: return "RECEIVED";
        case RequestState::Parsing: return "PARSING";
        case RequestState::Validating: return "VALIDATING";
        case RequestState::WaitingForRules: return "WAITING_FOR_RULES";
        case RequestState::Blocked: return "BLOCKED";
        case RequestState::WaitingForUser: return "WAITING_FOR_USER";
        case RequestState::Modified: return "MODIFIED";
        case RequestState::Released: return "RELEASED";
        case RequestState::Forwarding: return "FORWARDING";
        case RequestState::ReceivingResponse: return "RECEIVING_RESPONSE";
        case RequestState::ProcessingResponse: return "PROCESSING_RESPONSE";
        case RequestState::WaitingForResponseReview: return "WAITING_FOR_RESPONSE_REVIEW";
        case RequestState::ReturningToAgent: return "RETURNING_TO_AGENT";
        case RequestState::Completed: return "COMPLETED";
        case RequestState::Failed: return "FAILED";
        case RequestState::Cancelled: return "CANCELLED";
        case RequestState::Timeout: return "TIMEOUT";
        case RequestState::Mocked: return "MOCKED";
        case RequestState::Rejected: return "REJECTED";
        case RequestState::StreamInterrupted: return "STREAM_INTERRUPTED";
    }
    return "UNKNOWN";
}

RequestState stateFromString(const std::string& s) {
    if (s == "RECEIVED") return RequestState::Received;
    if (s == "PARSING") return RequestState::Parsing;
    if (s == "VALIDATING") return RequestState::Validating;
    if (s == "WAITING_FOR_RULES") return RequestState::WaitingForRules;
    if (s == "BLOCKED") return RequestState::Blocked;
    if (s == "WAITING_FOR_USER") return RequestState::WaitingForUser;
    if (s == "MODIFIED") return RequestState::Modified;
    if (s == "RELEASED") return RequestState::Released;
    if (s == "FORWARDING") return RequestState::Forwarding;
    if (s == "RECEIVING_RESPONSE") return RequestState::ReceivingResponse;
    if (s == "PROCESSING_RESPONSE") return RequestState::ProcessingResponse;
    if (s == "WAITING_FOR_RESPONSE_REVIEW") return RequestState::WaitingForResponseReview;
    if (s == "RETURNING_TO_AGENT") return RequestState::ReturningToAgent;
    if (s == "COMPLETED") return RequestState::Completed;
    if (s == "FAILED") return RequestState::Failed;
    if (s == "CANCELLED") return RequestState::Cancelled;
    if (s == "TIMEOUT") return RequestState::Timeout;
    if (s == "MOCKED") return RequestState::Mocked;
    if (s == "REJECTED") return RequestState::Rejected;
    if (s == "STREAM_INTERRUPTED") return RequestState::StreamInterrupted;
    return RequestState::Received;
}

std::shared_ptr<RequestContext> RequestContext::create(const std::string& method, const std::string& path) {
    auto ctx = std::make_shared<RequestContext>();
    ctx->id = generateRequestId();
    ctx->traceId = generateTraceId();
    ctx->spanId = generateSpanId();
    if (ctx->sessionId.empty()) ctx->sessionId = "session-" + ctx->traceId;
    ctx->method = method;
    ctx->path = path;
    ctx->createdAt = nowMillis();
    ctx->updatedAt = ctx->createdAt;
    ctx->cancelFlag = std::make_shared<std::atomic<bool>>(false);
    return ctx;
}

void RequestContext::setState(RequestState s) {
    state = s;
    updatedAt = nowMillis();
    Json ev;
    ev["requestId"] = id;
    ev["state"] = stateToString(s);
    ev["at"] = iso8601(updatedAt);
    EventBus::instance().publish("request.state", ev);
}

void RequestContext::recordEvent(const std::string& kind, const Json& data) {
    Json ev = data;
    ev["requestId"] = id;
    ev["kind"] = kind;
    ev["at"] = iso8601Now();
    EventBus::instance().publish("request.event", ev);
}

Json RequestContext::toJson(bool includeBody) const {
    Json j;
    j["id"] = id;
    j["projectId"] = projectId;
    j["traceId"] = traceId;
    j["spanId"] = spanId;
    j["parentSpanId"] = parentSpanId;
    j["sessionId"] = sessionId;
    j["taskId"] = taskId;
    j["agentSource"] = agentSource;
    j["method"] = method;
    j["path"] = path;
    j["protocol"] = protocol;
    j["providerId"] = providerId;
    j["model"] = model;
    j["localKeyId"] = localKeyId;
    j["stream"] = stream;
    j["state"] = stateToString(state);
    j["forwardStatus"] = forwardStatus;
    j["intercepted"] = intercepted;
    j["modified"] = modified;
    j["mocked"] = mocked;
    j["replayed"] = replayed;
    j["replayOf"] = replayOf;
    j["error"] = error;
    j["note"] = note;
    j["captureMode"] = captureMode;
    j["tags"] = tags;
    j["createdAt"] = iso8601(createdAt);
    j["updatedAt"] = iso8601(updatedAt);
    j["latencyMs"] = latencyMs;
    if (includeBody) {
        j["body"] = currentBody;
        j["originalBody"] = originalBody;
    }
    Json hs = Json::array();
    for (const auto& kv : headers) {
        Json h;
        h["name"] = kv.first;
        h["value"] = SensitiveFilter::instance().applyRulesToText(
            SensitiveFilter::instance().maskHeaderValue(kv.first, kv.second), "display");
        hs.push_back(h);
    }
    j["headers"] = hs;
    j["bodySize"] = originalBody.size();
    return j;
}

} // namespace agentlens
