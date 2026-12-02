#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/provider/ProtocolTransform.h"
#include "agentlens/network/UpstreamClient.h"
#include "agentlens/parser/RequestParser.h"
#include "agentlens/parser/SseParser.h"
#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/rules/RuleEngine.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/analytics/TokenAnalyzer.h"
#include "agentlens/analytics/CostAnalyzer.h"
#include "agentlens/analytics/BudgetEvaluator.h"
#include "agentlens/tracing/TraceManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <thread>
#include <chrono>

namespace agentlens {

ProxyEngine& ProxyEngine::instance() {
    static ProxyEngine inst;
    return inst;
}

static std::string jsonHeaderValue(const std::vector<std::pair<std::string, std::string>>& headers,
                                   const std::string& name) {
    for (const auto& kv : headers)
        if (toLower(kv.first) == toLower(name)) return kv.second;
    return "";
}

std::string ProxyEngine::stripVersionPrefix(const std::string& path, const std::string& baseUrl) {
    std::string p = path;
    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    bool baseHasV1 = endsWith(toLower(base), "/v1") || endsWith(toLower(base), "/v1beta") ||
                     contains(toLower(base), "/v1/") || endsWith(toLower(base), "/v1beta/models");
    if (baseHasV1) {
        if (startsWith(p, "/v1beta/")) p = p.substr(7);
        else if (startsWith(p, "/v1/")) p = p.substr(3);
    }
    return p.empty() ? "/" : p;
}

ProxyResult ProxyEngine::buildMockResult(const Json& spec, const std::string& protocol,
                                         const std::string& model) {
    ProxyResult r;
    r.statusCode = spec.value("statusCode", 200);
    r.stream = spec.value("stream", false);
    std::string body = spec.value("body", "");
    std::string kind = spec.value("kind", "text");
    if (body.empty() && (kind == "text" || kind == "json")) {
        body = buildTextResponse(model, spec.value("text", "Mock response"), protocol);
    }
    r.body = body;
    Json headers = spec.value("headers", Json::object());
    if (headers.is_object()) {
        for (auto it = headers.begin(); it != headers.end(); ++it) {
            if (it.value().is_string()) r.headers.emplace_back(it.key(), it.value().get<std::string>());
        }
    }
    if (jsonHeaderValue(r.headers, "Content-Type").empty())
        r.headers.emplace_back("Content-Type", "application/json");
    if (spec.value("disconnect", false)) { r.error = "mock disconnect"; r.statusCode = 0; }
    if (spec.value("timeout", false)) { r.error = "mock timeout"; r.statusCode = 0; }
    int delay = spec.value("delayMs", 0);
    if (delay > 0 && delay < 600000) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    return r;
}

bool ProxyEngine::runInterceptionAndRules(std::shared_ptr<RequestContext> ctx, ProxyResult& earlyOut) {
    auto& cfg = ConfigManager::instance();
    std::string modeStr = cfg.getString("interception.mode", "auto");
    int timeoutSeconds = cfg.getInt("interception.timeoutSeconds", 300);
    std::string timeoutPolicy = cfg.getString("interception.timeoutPolicy", "release");

    ctx->setState(RequestState::WaitingForRules);

    // Evaluate rules first (may modify body/model and set a verdict).
    RuleEvaluation eval = RuleEngine::instance().evaluate(*ctx, ctx->projectId);
    if (!eval.verdict.empty()) {
        ctx->recordEvent("rule_matched", {{"ruleId", eval.ruleId}, {"ruleName", eval.ruleName},
                                          {"verdict", eval.verdict}});
    }
    if (ctx->modified) {
        ctx->setState(RequestState::Modified);
        RequestStore::instance().addRequestVersion(ctx->id, ctx->currentBody, "rule-modified");
    }

    // A rule-level mock verdict always serves a mock immediately.
    if (eval.verdict == "mock") {
        Json mockSpec;
        if (MockManager::instance().enabled()) {
            mockSpec = MockManager::instance().resolveForRequest(ctx->projectId, ctx->currentBody,
                                                                 ctx->path, ctx->model);
        }
        if (!mockSpec.value("matched", false)) {
            mockSpec = {{"matched", true}, {"statusCode", 200},
                        {"body", buildTextResponse(ctx->model, "Mock response (no scenario matched).", ctx->protocol)}};
        }
        ctx->mocked = true;
        ctx->setState(RequestState::Mocked);
        earlyOut = buildMockResult(mockSpec, ctx->protocol, ctx->model);
        return false;
    }

    if (eval.verdict == "block") {
        ctx->setState(RequestState::Blocked);
        earlyOut.statusCode = 403;
        earlyOut.headers.emplace_back("Content-Type", "application/json");
        earlyOut.body = Json({{"error", {{"message", "Request blocked by rule: " + eval.ruleName},
                                          {"type", "blocked_by_rule"}}}}).dump();
        return false;
    }

    // Decide whether to intercept for human review.
    bool needReview = false;
    std::string reason;
    if (modeStr == "mock") {
        // Explicit global mock mode: always serve a mock, no review.
        Json mockSpec;
        if (MockManager::instance().enabled()) {
            mockSpec = MockManager::instance().resolveForRequest(ctx->projectId, ctx->currentBody,
                                                                 ctx->path, ctx->model);
        }
        if (!mockSpec.value("matched", false)) {
            mockSpec = {{"matched", true}, {"statusCode", 200},
                        {"body", buildTextResponse(ctx->model, "Mock response (no scenario matched).", ctx->protocol)}};
        }
        ctx->mocked = true;
        ctx->setState(RequestState::Mocked);
        earlyOut = buildMockResult(mockSpec, ctx->protocol, ctx->model);
        return false;
    }
    InterceptionMode qmode = InterceptionQueue::instance().mode();
    if (qmode == InterceptionMode::ReviewAll) { needReview = true; reason = "All requests reviewed"; }
    else if (qmode == InterceptionMode::Block) {
        ctx->setState(RequestState::Blocked);
        earlyOut.statusCode = 403;
        earlyOut.headers.emplace_back("Content-Type", "application/json");
        earlyOut.body = Json({{"error", {{"message", "All requests blocked (block mode)"}}}}).dump();
        return false;
    } else if (qmode == InterceptionMode::Selective) {
        // Selective: intercept if rules said so, or if request has tools/stream per config
        bool wantTools = cfg.getBool("interception.selectiveTools", false);
        bool wantStream = cfg.getBool("interception.selectiveStream", false);
        if ((wantTools && !ctx->parsed.tools.empty()) || (wantStream && ctx->stream)) {
            needReview = true; reason = "Selective interception";
        }
    }
    if (eval.verdict == "intercept") { needReview = true; reason = "Rule: " + eval.ruleName; }
    if (modeStr == "review_all") { needReview = true; if (reason.empty()) reason = "Review all (config)"; }
    if (modeStr == "rules" && eval.verdict == "intercept") { needReview = true; }

    if (needReview) {
        std::string decision = InterceptionQueue::instance().waitForDecision(ctx, timeoutSeconds, timeoutPolicy, reason);
        if (decision == "block" || decision == "reject") {
            ctx->setState(RequestState::Blocked);
            earlyOut.statusCode = 403;
            earlyOut.headers.emplace_back("Content-Type", "application/json");
            earlyOut.body = Json({{"error", {{"message", "Request blocked by reviewer"}}}}).dump();
            return false;
        }
        if (decision == "mock") {
            ctx->mocked = true;
            ctx->setState(RequestState::Mocked);
            Json spec = ctx->decisionResponse;
            if (spec.is_null() || !spec.is_object() || spec.empty()) {
                spec = {{"statusCode", 200}, {"body", buildTextResponse(ctx->model, "Mock (reviewer).", ctx->protocol)}};
            }
            earlyOut = buildMockResult(spec, ctx->protocol, ctx->model);
            return false;
        }
        if (decision == "release") {
            if (!ctx->decisionBody.empty() && ctx->decisionBody != ctx->originalBody) {
                ctx->currentBody = ctx->decisionBody;
                ctx->modified = true;
                RequestStore::instance().addRequestVersion(ctx->id, ctx->currentBody, "reviewer-modified");
            }
            ctx->setState(RequestState::Released);
            // Persist interception/modification flags now that the reviewer decided.
            RequestStore::instance().saveRequest(*ctx);
        }
    }

    // Global mock manager enabled (but not in explicit mock mode): serve a mock
    // after any human review has completed, so no upstream is required.
    if (MockManager::instance().enabled()) {
        Json mockSpec = MockManager::instance().resolveForRequest(ctx->projectId, ctx->currentBody,
                                                                  ctx->path, ctx->model);
        if (!mockSpec.value("matched", false)) {
            mockSpec = {{"matched", true}, {"statusCode", 200},
                        {"body", buildTextResponse(ctx->model, "Mock response (no scenario matched).", ctx->protocol)}};
        }
        ctx->mocked = true;
        ctx->setState(RequestState::Mocked);
        earlyOut = buildMockResult(mockSpec, ctx->protocol, ctx->model);
        return false;
    }
    return true;
}

void ProxyEngine::persistResponse(std::shared_ptr<RequestContext> ctx, const ResponseRecord& rec,
                                  const ParsedResponse& parsed) {
    std::string respId = RequestStore::instance().saveResponse(rec);
    // Usage + cost
    Json tokens;
    TokenEstimate est = TokenAnalyzer::instance().forRequest(parseJsonOrDefault(ctx->currentBody, Json::object()));
    TokenEstimate outEst = TokenAnalyzer::instance().forResponse(parsed.raw);
    tokens["inputTokens"] = parsed.usage.present ? parsed.usage.promptTokens : est.inputTokens;
    tokens["outputTokens"] = parsed.usage.present ? parsed.usage.completionTokens : outEst.outputTokens;
    tokens["totalTokens"] = parsed.usage.present ? parsed.usage.totalTokens
                                                  : (tokens["inputTokens"].get<int>() + tokens["outputTokens"].get<int>());
    tokens["cacheTokens"] = parsed.usage.cacheTokens;
    tokens["reasoningTokens"] = parsed.usage.reasoningTokens;
    std::string source = parsed.usage.present ? "provider" : "estimate";
    CostBreakdown cost = CostAnalyzer::instance().computeForModel(ctx->model, TokenEstimate{
        tokens["inputTokens"].get<int>(), tokens["outputTokens"].get<int>(),
        tokens["totalTokens"].get<int>(), source});
    RequestStore::instance().saveUsage(ctx->id, respId, ctx->projectId, ctx->providerId, ctx->model,
                                       tokens, source, cost.totalCost, cost.currency);
    RequestStore::instance().saveToolCalls(ctx->id, respId, ctx->traceId, ctx->model, parsed.toolCalls);
    BudgetEvaluator::instance().maybeEvaluate();

    // Record trace span so the trace explorer has data. ctx->createdAt is the
    // request start; latencyMs covers the round trip.
    if (!ctx->traceId.empty()) {
        Json attrs;
        attrs["model"] = ctx->model;
        attrs["providerId"] = ctx->providerId;
        attrs["statusCode"] = rec.statusCode;
        attrs["stream"] = rec.stream;
        attrs["mocked"] = ctx->mocked;
        TraceManager::instance().recordRequestSpan(
            ctx->traceId, ctx->id, ctx->parentSpanId, ctx->spanId.empty() ? ctx->id : ctx->spanId,
            ctx->path, ctx->createdAt, ctx->createdAt + rec.latencyMs,
            rec.statusCode > 0 && rec.statusCode < 400 ? "ok" : "error", attrs);
    }

    Json ev;
    ev["requestId"] = ctx->id;
    ev["responseId"] = respId;
    ev["statusCode"] = rec.statusCode;
    ev["latencyMs"] = rec.latencyMs;
    ev["ttftMs"] = rec.ttftMs;
    ev["usage"] = tokens;
    ev["cost"] = cost.totalCost;
    ev["model"] = ctx->model;
    EventBus::instance().publish("response.captured", ev);
}

ProxyResult ProxyEngine::process(std::shared_ptr<RequestContext> ctx, bool streamClient,
                                 std::function<void(const char*, size_t)> onChunk) {
    ProxyResult result;
    ctx->setState(RequestState::Parsing);
    ctx->parsed = RequestParser::parse(ctx->path, ctx->currentBody);
    if (ctx->parsed.protocol == "mcp" && !ConfigManager::instance().getBool("mcp.enabled", true)) {
        ctx->parsed.protocol = "openai_chat";
        result.statusCode = 400;
        result.body = Json{{"jsonrpc", "2.0"},
                           {"error", {{"code", -32000}, {"message", "MCP capture disabled"}}}}.dump();
        result.headers.emplace_back("Content-Type", "application/json");
        return result;
    }
    if (!ctx->model.empty()) {
        // keep client-provided model as primary; may be overridden by binding
    }
    if (ctx->parsed.model.empty()) ctx->parsed.model = ctx->model;
    if (ctx->model.empty()) ctx->model = ctx->parsed.model;
    ctx->stream = ctx->parsed.stream;
    ctx->protocol = ctx->parsed.protocol;
    RequestStore::instance().saveRequest(*ctx);
    // Persist tool definitions declared in the request so the tool-call view can
    // show what tools the agent offered (previously never persisted).
    if (!ctx->parsed.tools.empty())
        RequestStore::instance().saveToolDefinitions(ctx->projectId, ctx->id, ctx->parsed.tools);
    RequestStore::instance().saveToolResults(ctx->id, ctx->parsed.messages);

    ctx->setState(RequestState::Validating);

    // Interception + rules run BEFORE provider resolution so that a block rule,
    // a manual mock, or a global mock mode can short-circuit without requiring a
    // configured provider/credential. (This matches live behaviour: you can
    // block or mock traffic even before wiring up an upstream.)
    ProxyResult early;
    if (!runInterceptionAndRules(ctx, early)) {
        // persist response record for mock/block
        ResponseRecord rec;
        rec.requestId = ctx->id;
        rec.traceId = ctx->traceId;
        rec.statusCode = early.statusCode;
        rec.body = early.body;
        rec.bodySize = (int)early.body.size();
        rec.model = ctx->model;
        rec.providerId = ctx->providerId;
        rec.headers = early.headers;
        rec.latencyMs = nowMillis() - ctx->createdAt;
        rec.injected = ctx->mocked;
        ParsedResponse parsed = ResponseParser::parse(ctx->protocol, early.body);
        persistResponse(ctx, rec, parsed);
        RequestStore::instance().saveRequest(*ctx);
        RequestStore::instance().updateRequestState(ctx->id, ctx->stateName(),
            ctx->mocked ? "mocked" : "blocked", early.error, rec.latencyMs);
        Json ev; ev["requestId"] = ctx->id; ev["body"] = early.body; ev["statusCode"] = early.statusCode;
        EventBus::instance().publish("request.completed", ev);
        return early;
    }

    // Resolve ordered attempts. With failover enabled we can retry/switch on
    // transport errors or retryable HTTP statuses; streaming failover is only
    // safe before any chunk has been emitted to the client.
    ProviderRecord prov;
    ModelRecord model;
    auto candidates = ProviderManager::instance().resolveCandidates(ctx->model, ctx->projectId);
    if (candidates.empty()) {
        ctx->setState(RequestState::Failed);
        RequestStore::instance().updateRequestState(ctx->id, "FAILED", "", "No provider/model configured");
        result.statusCode = 503;
        result.headers.emplace_back("Content-Type", "application/json");
        result.body = Json({{"error", {{"message", "No provider or model configured. Add a provider and model in settings."},
                                        {"type", "configuration_error"}}}}).dump();
        return result;
    }
    prov = candidates.front().first;
    model = candidates.front().second;
    ctx->providerId = prov.id;
    if (!model.modelId.empty() && ctx->model.empty()) ctx->model = model.modelId;
    RequestStore::instance().saveRequest(*ctx);

    bool failoverEnabled = ConfigManager::instance().getBool("health.failoverEnabled", true);
    // Preselect a usable chain: skip providers in cooldown and those without a
    // decryptable key. Retry/failover loops below only see this chain.
    std::vector<std::pair<ProviderRecord, ModelRecord>> attempts;
    bool missingKey = false;
    for (const auto& cand : candidates) {
        if (!HealthMonitor::instance().isAvailable(cand.first.id)) continue;
        std::string key;
        if (!ProviderManager::instance().getDecryptedKey(cand.first.id, key) || key.empty()) {
            missingKey = true;
            continue;
        }
        attempts.push_back(cand);
        if (!failoverEnabled) break;
    }
    if (attempts.empty()) {
        ctx->setState(RequestState::Failed);
        std::string reason = missingKey ? "Provider API key missing"
                                        : "No available provider";
        RequestStore::instance().updateRequestState(ctx->id, "FAILED", "", reason);
        result.statusCode = missingKey ? 502 : 503;
        result.headers.emplace_back("Content-Type", "application/json");
        result.body = Json({{"error", {{"message", missingKey
            ? "Provider API key is not configured or could not be decrypted."
            : "No available provider/model configured."},
            {"type", missingKey ? "credential_error" : "configuration_error"}}}}).dump();
        return result;
    }
    const size_t maxAttempts = attempts.size();

    // Build upstream request helpers. Each attempt rebuilds URL/headers/key so a
    // failover provider is fully self-contained.
    auto buildUreq = [&](const ProviderRecord& p, const ModelRecord& m, std::string* outUpProtocol) {
        std::string key;
        ProviderManager::instance().getDecryptedKey(p.id, key);
        const std::string ppath = stripVersionPrefix(ctx->path, p.baseUrl);
        ProviderManager::UpstreamSpec s = ProviderManager::instance().buildUpstream(
            p, m, ppath, ctx->currentBody, ctx->headers, key, ctx->protocol);
        UpstreamRequest r;
        r.method = "POST";
        r.url = s.url;
        r.headers = s.headers;
        r.body = s.body;   // transformed into the upstream wire format
        r.timeoutMs = s.timeoutMs > 0 ? s.timeoutMs : 60000;
        r.connectTimeoutMs = 15000;
        r.proxyUrl = s.proxyUrl;
        r.tlsVerify = s.tlsVerify;
        if (outUpProtocol) *outUpProtocol = s.protocol;
        return r;
    };
    auto noteFailover = [&](const ProviderRecord& from, const ProviderRecord& to,
                            const std::string& reason) {
        DatabaseManager::instance().execute(
            "INSERT INTO failover_log (id,from_provider,to_provider,request_id,reason,created_at) "
            "VALUES (?,?,?,?,?,?)",
            {generateId("failover"), from.id, to.id, ctx->id, reason, iso8601Now()});
        NotificationManager::instance().publishDeduped(
            "failover:" + from.id, 60, "health", "high",
            "Provider failover: " + from.name + " -> " + to.name, reason,
            "provider", to.id);
    };

    ctx->setState(RequestState::Forwarding);
    ctx->forwardedAt = nowMillis();
    RequestStore::instance().updateRequestState(ctx->id, "FORWARDING", "forwarding");

    bool wantStream = ctx->stream && streamClient;
    std::string accumulated;   // full response body (for capture)
    int64_t start = nowMillis();
    int64_t ttft = 0;

    if (wantStream) {
        ctx->setState(RequestState::ReceivingResponse);
        SseParser sse;
        std::vector<SseEvent> allEvents;
        int chunkCount = 0;
        UpstreamResponse uresp;
        for (size_t attempt = 0; attempt < maxAttempts; ++attempt) {
            prov = attempts[attempt].first;
            model = attempts[attempt].second;
            ctx->providerId = prov.id;
            std::string upProtocol = prov.protocol;
            UpstreamRequest ureq = buildUreq(prov, model, &upProtocol);
            // When the upstream wire format differs from the client protocol,
            // translate the streaming events back to the client's format.
            ProtocolTransform::StreamConverter converter(upProtocol, ctx->protocol);
            bool translating = converter.active();
            result.statusCode = 0;
            result.headers.clear();
            accumulated.clear();
            allEvents.clear();
            chunkCount = 0;
            ttft = 0;
            bool abortAttempt = false;
            bool emitted = false;
            uresp = UpstreamClient::instance().sendStream(
                ureq,
                [&](int status, const std::vector<std::pair<std::string, std::string>>& headers) {
                    if (UpstreamClient::isRetryableStatus(status)) { abortAttempt = true; return; }
                    result.statusCode = status;
                    for (const auto& kv : headers) {
                        std::string l = toLower(kv.first);
                        if (l == "content-length" || l == "transfer-encoding" || l == "connection" ||
                            l == "content-encoding") continue;
                        result.headers.push_back(kv);
                    }
                    if (translating) {
                        // Translated streams are always Anthropic SSE.
                        for (auto& kv : result.headers)
                            if (toLower(kv.first) == "content-type") kv.second = "text/event-stream";
                        if (jsonHeaderValue(result.headers, "Content-Type").empty())
                            result.headers.emplace_back("Content-Type", "text/event-stream");
                    } else if (jsonHeaderValue(result.headers, "Content-Type").empty()) {
                        result.headers.emplace_back("Content-Type", "text/event-stream");
                    }
                    result.stream = true;
                },
                [&](const char* data, size_t len) -> bool {
                    if (abortAttempt) return false;
                    if (chunkCount == 0) ttft = nowMillis() - start;
                    chunkCount++;
                    accumulated.append(data, len);
                    sse.feed(data, len);
                    auto evs = sse.takeEvents();
                    for (auto& e : evs) allEvents.push_back(e);
                    emitted = true;
                    if (translating) {
                        std::string converted = converter.feed(data, len);
                        if (!converted.empty() && onChunk) onChunk(converted.data(), converted.size());
                    } else if (onChunk) {
                        onChunk(data, len);
                    }
                    Json ev; ev["requestId"] = ctx->id; ev["chunk"] = std::string(data, len);
                    ev["index"] = chunkCount; ev["at"] = iso8601Now();
                    EventBus::instance().publish("stream.chunk", ev);
                    return true;
                },
                ctx->cancelFlag.get());
            bool retryable = abortAttempt || (!uresp.error.empty() && !emitted &&
                                              UpstreamClient::isRetryableStatus(uresp.statusCode));
            if (retryable && attempt + 1 < maxAttempts && !emitted) {
                std::string reason = abortAttempt ? ("HTTP " + std::to_string(uresp.statusCode))
                                                  : uresp.error;
                HealthMonitor::instance().recordFailure(prov.id, reason);
                noteFailover(prov, attempts[attempt + 1].first, reason);
                if (attempts[attempt + 1].first.retryIntervalMs > 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(
                        attempts[attempt + 1].first.retryIntervalMs));
                result.stream = false;
                sse = SseParser();
                continue;
            }
            // Flush any tail held by the converter.
            if (translating) {
                std::string tail = converter.finish();
                if (!tail.empty() && onChunk) onChunk(tail.data(), tail.size());
            }
            break;
        }

        if (!uresp.error.empty() && accumulated.empty()) {
            HealthMonitor::instance().recordFailure(prov.id, uresp.error);
            ctx->setState(RequestState::Failed);
            RequestStore::instance().updateRequestState(ctx->id, "FAILED", "error", uresp.error);
            result.statusCode = 502;
            result.stream = false;
            result.headers.emplace_back("Content-Type", "application/json");
            result.body = Json({{"error", {{"message", "Upstream error: " + uresp.error}}}}).dump();
            return result;
        }
        // Aggregate SSE for capture. When the upstream wire format differs from
        // the client protocol, aggregate using the upstream format so text and
        // tool calls are parsed from the events that actually arrived.
        std::string aggProtocol = ProtocolTransform::family(ctx->protocol) ==
                                          ProtocolTransform::family(prov.protocol)
                                      ? ctx->protocol : prov.protocol;
        Json agg;
        if (aggProtocol == "anthropic") agg = SseParser::aggregateAnthropic(allEvents);
        else if (aggProtocol == "gemini") agg = SseParser::aggregateGemini(allEvents);
        else agg = SseParser::aggregateOpenAI(allEvents);

        ResponseRecord rec;
        rec.requestId = ctx->id;
        rec.traceId = ctx->traceId;
        rec.statusCode = result.statusCode;
        rec.body = accumulated;
        rec.bodySize = (int)accumulated.size();
        rec.model = ctx->model;
        rec.providerId = ctx->providerId;
        rec.ttftMs = ttft;
        rec.latencyMs = nowMillis() - start;
        rec.stream = true;
        rec.chunkCount = chunkCount;
        rec.headers = result.headers; // persist upstream response headers
        Json usage = agg.value("usage", Json::object());
        rec.usage = usage;
        rec.finishReason = agg.value("finishReason", "");
        ParsedResponse parsed;
        parsed.protocol = ctx->protocol;
        parsed.parsed = true;
        parsed.assistantText = agg.value("text", "");
        parsed.raw = agg;
        parsed.finishReason = rec.finishReason;
        // Carry streamed tool calls into the parsed response so they get
        // persisted (previously dropped for streaming responses).
        if (agg.contains("toolCalls") && agg["toolCalls"].is_array()) {
            for (const auto& tc : agg["toolCalls"]) {
                ToolCallInfo info;
                info.id = tc.value("id", "");
                info.name = tc.value("name", "");
                info.arguments = tc.contains("arguments")
                                     ? (tc["arguments"].is_string() ? tc["arguments"].get<std::string>()
                                                                    : tc["arguments"].dump())
                                     : "";
                parsed.toolCalls.push_back(std::move(info));
            }
        }
        if (usage.is_object() && !usage.empty()) {
            parsed.usage.present = true;
            parsed.usage.promptTokens = usage.value("prompt_tokens", usage.value("input_tokens", usage.value("promptTokenCount", 0)));
            parsed.usage.completionTokens = usage.value("completion_tokens", usage.value("output_tokens", usage.value("completionTokenCount", 0)));
            parsed.usage.totalTokens = usage.value("total_tokens", usage.value("totalTokenCount", 0));
            parsed.usage.cacheTokens = usage.value("cache_read_input_tokens", 0);
        }
        persistResponse(ctx, rec, parsed);
        if (result.statusCode > 0 && result.statusCode < 400)
            HealthMonitor::instance().recordSuccess(prov.id);
        ctx->latencyMs = nowMillis() - ctx->createdAt;
        ctx->setState(RequestState::Completed);
        RequestStore::instance().updateRequestState(ctx->id, "COMPLETED", "streamed", "", ctx->latencyMs);
        Json ev; ev["requestId"] = ctx->id; ev["stream"] = true; ev["chunks"] = chunkCount;
        EventBus::instance().publish("request.completed", ev);
        return result;
    }

    // Non-stream (buffered) path
    ctx->setState(RequestState::ReceivingResponse);
    UpstreamResponse uresp;
    std::string lastUpProtocol = prov.protocol;
    for (size_t attempt = 0; attempt < maxAttempts; ++attempt) {
        prov = attempts[attempt].first;
        model = attempts[attempt].second;
        ctx->providerId = prov.id;
        UpstreamRequest ureq = buildUreq(prov, model, &lastUpProtocol);
        uresp = UpstreamClient::instance().send(ureq, ctx->cancelFlag.get());
        const bool retryable = (!uresp.error.empty() && uresp.body.empty() && uresp.statusCode == 0) ||
                               UpstreamClient::isRetryableStatus(uresp.statusCode);
        if (retryable && attempt + 1 < maxAttempts) {
            std::string reason = uresp.error.empty()
                ? ("HTTP " + std::to_string(uresp.statusCode)) : uresp.error;
            HealthMonitor::instance().recordFailure(prov.id, reason);
            noteFailover(prov, attempts[attempt + 1].first, reason);
            if (attempts[attempt + 1].first.retryIntervalMs > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(
                    attempts[attempt + 1].first.retryIntervalMs));
            continue;
        }
        break;
    }
    if ((!uresp.error.empty() && uresp.body.empty() && uresp.statusCode == 0) ||
        UpstreamClient::isRetryableStatus(uresp.statusCode)) {
        HealthMonitor::instance().recordFailure(prov.id, uresp.error.empty()
            ? ("HTTP " + std::to_string(uresp.statusCode)) : uresp.error);
        ctx->setState(RequestState::Failed);
        RequestStore::instance().updateRequestState(ctx->id, "FAILED", "error", uresp.error);
        result.statusCode = 502;
        result.headers.emplace_back("Content-Type", "application/json");
        result.body = Json({{"error", {{"message", "Upstream request failed: " + uresp.error}}}}).dump();
        return result;
    }
    ctx->setState(RequestState::ProcessingResponse);

    // Translate the upstream response back into the client wire format when the
    // protocols differ (e.g. Anthropic client -> OpenAI upstream).
    std::string clientBody = uresp.body;
    if (uresp.statusCode >= 200 && uresp.statusCode < 300 &&
        ProtocolTransform::family(lastUpProtocol) != ProtocolTransform::family(ctx->protocol))
        clientBody = ProtocolTransform::toClient(lastUpProtocol, ctx->protocol, uresp.body);

    ResponseRecord rec;
    rec.requestId = ctx->id;
    rec.traceId = ctx->traceId;
    rec.statusCode = uresp.statusCode;
    rec.body = uresp.body;
    rec.bodySize = (int)uresp.body.size();
    rec.model = ctx->model;
    rec.providerId = ctx->providerId;
    rec.ttftMs = uresp.ttftMs;
    rec.latencyMs = uresp.totalMs;
    rec.stream = false;
    rec.headers = uresp.headers; // persist upstream response headers

    ParsedResponse parsed = ResponseParser::parse(ctx->protocol, clientBody);
    rec.usage = parsed.raw.contains("usage") ? parsed.raw["usage"] : Json::object();
    rec.finishReason = parsed.finishReason;
    persistResponse(ctx, rec, parsed);
    if (uresp.statusCode > 0 && uresp.statusCode < 400)
        HealthMonitor::instance().recordSuccess(prov.id);

    result.statusCode = uresp.statusCode;
    for (const auto& kv : uresp.headers) {
        std::string l = toLower(kv.first);
        if (l == "content-length" || l == "transfer-encoding" || l == "connection" ||
            l == "content-encoding") continue;
        result.headers.push_back(kv);
    }
    result.body = clientBody;
    ctx->latencyMs = nowMillis() - ctx->createdAt;
    ctx->setState(RequestState::ReturningToAgent);
    ctx->setState(RequestState::Completed);
    RequestStore::instance().updateRequestState(ctx->id, "COMPLETED", "ok", "", ctx->latencyMs);
    Json ev; ev["requestId"] = ctx->id; ev["statusCode"] = uresp.statusCode;
    ev["latencyMs"] = ctx->latencyMs;
    EventBus::instance().publish("request.completed", ev);
    return result;
}

ProxyResult ProxyEngine::replay(const std::string& path, const std::string& body,
                                const ReplayOptions& opts, Json& outResponseMeta) {
    ProxyResult result;
    auto ctx = RequestContext::create("POST", path);
    ctx->projectId = opts.projectId;
    ctx->replayed = true;
    ctx->replayOf = opts.replayOfRequestId;
    ctx->currentBody = opts.bodyOverride.empty() ? body : opts.bodyOverride;
    ctx->originalBody = ctx->currentBody;
    ctx->captureMode = "full";
    // Parse model from body
    Json b = parseJsonOrDefault(ctx->currentBody, Json::object());
    ctx->model = opts.modelOverride.empty() ? b.value("model", "") : opts.modelOverride;
    if (!opts.modelOverride.empty() && b.is_object()) {
        b["model"] = opts.modelOverride;
        ctx->currentBody = b.dump();
    }
    ctx->parsed = RequestParser::parse(path, ctx->currentBody);
    RequestStore::instance().saveToolResults(ctx->id, ctx->parsed.messages);
    ctx->protocol = ctx->parsed.protocol;
    ctx->stream = opts.stream;
    ctx->parsed.stream = opts.stream;
    RequestStore::instance().saveRequest(*ctx);

    // Mock mode: serve a canned/scenario response without contacting a provider.
    // forceMock is scoped to this replay call; the global switch is never changed.
    bool useMock = opts.forceMock || MockManager::instance().enabled() ||
                   ConfigManager::instance().getString("interception.mode", "auto") == "mock";
    if (useMock) {
        Json mockSpec;
        if (MockManager::instance().enabled()) {
            mockSpec = MockManager::instance().resolveForRequest(ctx->projectId, ctx->currentBody,
                                                                 ctx->path, ctx->model);
        }
        if (!mockSpec.value("matched", false)) {
            mockSpec = {{"matched", true}, {"statusCode", 200},
                        {"body", buildTextResponse(ctx->model, "Mock response (no scenario matched).", ctx->protocol)}};
        }
        ctx->mocked = true;
        ctx->setState(RequestState::Mocked);
        ProxyResult mockRes = buildMockResult(mockSpec, ctx->protocol, ctx->model);

        ResponseRecord rec;
        rec.requestId = ctx->id;
        rec.traceId = ctx->traceId;
        rec.statusCode = mockRes.statusCode;
        rec.body = mockRes.body;
        rec.bodySize = (int)mockRes.body.size();
        rec.model = ctx->model;
        rec.latencyMs = nowMillis() - ctx->createdAt;
        rec.injected = true;
        rec.headers = mockRes.headers;
        ParsedResponse parsedMock = ResponseParser::parse(ctx->protocol, mockRes.body);
        persistResponse(ctx, rec, parsedMock);
        ctx->latencyMs = rec.latencyMs;
        RequestStore::instance().saveRequest(*ctx);
        RequestStore::instance().updateRequestState(ctx->id, "MOCKED", "mocked", "", ctx->latencyMs);

        outResponseMeta["requestId"] = ctx->id;
        outResponseMeta["statusCode"] = mockRes.statusCode;
        outResponseMeta["latencyMs"] = rec.latencyMs;
        outResponseMeta["ttftMs"] = 0;
        outResponseMeta["model"] = ctx->model;
        outResponseMeta["outputText"] = parsedMock.assistantText;
        outResponseMeta["finishReason"] = parsedMock.finishReason;
        outResponseMeta["toolCalls"] = Json::array();
        for (const auto& tc : parsedMock.toolCalls)
            outResponseMeta["toolCalls"].push_back({{"id", tc.id}, {"name", tc.name}, {"arguments", tc.arguments}});
        outResponseMeta["error"] = mockRes.error;
        return mockRes;
    }

    ProviderRecord prov;
    ModelRecord model;
    bool resolved = false;
    if (!opts.providerIdOverride.empty()) {
        Json p = ProviderManager::instance().getProvider(opts.providerIdOverride);
        if (!p.is_null()) {
            prov.id = p.value("id", "");
            prov.baseUrl = p.value("baseUrl", "");
            prov.protocol = p.value("protocol", "openai_chat");
            prov.timeoutMs = p.value("timeoutMs", 60000);
            prov.headers = p.value("headers", Json::object());
            prov.tlsVerify = p.value("tlsVerify", true);
            prov.proxyUrl = p.value("proxyUrl", "");
            prov.networkMode = p.value("networkMode", "global");
            prov.settings = p.value("settings", Json::object());
            resolved = true;
        }
    }
    if (!resolved) resolved = ProviderManager::instance().resolve(ctx->model, ctx->projectId, prov, model);
    if (!resolved) {
        result.statusCode = 503;
        result.body = Json({{"error", {{"message", "No provider/model configured for replay"}}}}).dump();
        result.headers.emplace_back("Content-Type", "application/json");
        return result;
    }
    ctx->providerId = prov.id;
    RequestStore::instance().saveRequest(*ctx);

    std::string apiKey;
    ProviderManager::instance().getDecryptedKey(prov.id, apiKey);
    if (apiKey.empty()) {
        result.statusCode = 502;
        result.body = Json({{"error", {{"message", "Provider API key missing for replay"}}}}).dump();
        result.headers.emplace_back("Content-Type", "application/json");
        return result;
    }
    std::string upstreamPath = path;
    std::string base = prov.baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    bool baseHasV1 = endsWith(toLower(base), "/v1") || endsWith(toLower(base), "/v1beta");
    if (baseHasV1) {
        if (startsWith(upstreamPath, "/v1beta/")) upstreamPath = upstreamPath.substr(7);
        else if (startsWith(upstreamPath, "/v1/")) upstreamPath = upstreamPath.substr(3);
    }
    ProviderManager::UpstreamSpec spec = ProviderManager::instance().buildUpstream(
        prov, model, upstreamPath, ctx->currentBody, ctx->headers, apiKey, ctx->protocol);
    UpstreamRequest ureq;
    ureq.method = "POST";
    ureq.url = spec.url;
    ureq.headers = spec.headers;
    ureq.body = spec.body;
    ureq.timeoutMs = spec.timeoutMs > 0 ? spec.timeoutMs : 60000;
    ureq.tlsVerify = spec.tlsVerify;
    ureq.proxyUrl = spec.proxyUrl;

    int64_t start = nowMillis();
    UpstreamResponse uresp = UpstreamClient::instance().send(ureq, ctx->cancelFlag.get());
    std::string clientBody = uresp.body;
    if (uresp.statusCode >= 200 && uresp.statusCode < 300 &&
        ProtocolTransform::family(spec.protocol) != ProtocolTransform::family(ctx->protocol))
        clientBody = ProtocolTransform::toClient(spec.protocol, ctx->protocol, uresp.body);
    ParsedResponse parsed = ResponseParser::parse(ctx->protocol, clientBody);

    ResponseRecord rec;
    rec.requestId = ctx->id;
    rec.traceId = ctx->traceId;
    rec.statusCode = uresp.statusCode;
    rec.body = uresp.body;
    rec.bodySize = (int)uresp.body.size();
    rec.model = ctx->model;
    rec.providerId = ctx->providerId;
    rec.ttftMs = uresp.ttftMs;
    rec.latencyMs = nowMillis() - start;
    rec.headers = uresp.headers;
    persistResponse(ctx, rec, parsed);
    ctx->latencyMs = nowMillis() - ctx->createdAt;
    ctx->setState(RequestState::Completed);
    RequestStore::instance().updateRequestState(ctx->id, "COMPLETED", "replayed", "", ctx->latencyMs);

    result.statusCode = uresp.statusCode;
    result.body = clientBody;
    result.headers.emplace_back("Content-Type", "application/json");
    outResponseMeta["requestId"] = ctx->id;
    outResponseMeta["statusCode"] = uresp.statusCode;
    outResponseMeta["latencyMs"] = rec.latencyMs;
    outResponseMeta["ttftMs"] = rec.ttftMs;
    outResponseMeta["model"] = ctx->model;
    outResponseMeta["providerId"] = ctx->providerId;
    outResponseMeta["outputText"] = parsed.assistantText;
    outResponseMeta["usage"] = parsed.usage.present ? Json({{"inputTokens", parsed.usage.promptTokens},
        {"outputTokens", parsed.usage.completionTokens}, {"totalTokens", parsed.usage.totalTokens}}) : Json::object();
    outResponseMeta["finishReason"] = parsed.finishReason;
    outResponseMeta["toolCalls"] = Json::array();
    for (const auto& tc : parsed.toolCalls)
        outResponseMeta["toolCalls"].push_back({{"id", tc.id}, {"name", tc.name}, {"arguments", tc.arguments}});
    outResponseMeta["error"] = uresp.error;
    return result;
}

} // namespace agentlens
