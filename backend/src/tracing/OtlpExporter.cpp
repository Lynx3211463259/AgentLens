#include "agentlens/tracing/OtlpExporter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/network/UpstreamClient.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"

#include <algorithm>
#include <chrono>
#include <sstream>

namespace agentlens {

namespace {

std::vector<std::pair<std::string, std::string>> configuredHeaders() {
    Json h = ConfigManager::instance().get("otlp.headers", Json::object());
    std::vector<std::pair<std::string, std::string>> out;
    if (!h.is_object()) return out;
    for (auto it = h.begin(); it != h.end(); ++it) {
        if (it.value().is_string())
            out.emplace_back(it.key(), it.value().get<std::string>());
        else if (!it.value().is_null())
            out.emplace_back(it.key(), it.value().dump());
    }
    return out;
}

Json attribute(const std::string& key, const Json& value) {
    Json out;
    out["key"] = key;
    if (value.is_string()) out["value"] = {{"stringValue", value.get<std::string>()}};
    else if (value.is_boolean()) out["value"] = {{"boolValue", value.get<bool>()}};
    else if (value.is_number_integer()) out["value"] = {{"intValue", value.get<int64_t>()}};
    else if (value.is_number_float()) out["value"] = {{"doubleValue", value.get<double>()}};
    else out["value"] = {{"stringValue", value.dump()}};
    return out;
}

// OTLP requires 16/8 byte IDs encoded as 32/16 lowercase hex characters.
// Trace/span IDs already stored by AgentLens are reused when valid; otherwise
// derive deterministic IDs from the request id.
std::string normalizedId(const std::string& value, size_t bytes) {
    std::string s = value;
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '-' || c == '_' || c == ':'; }), s.end());
    while (s.size() < bytes * 2) s += "0";
    if (s.size() > bytes * 2) s = s.substr(s.size() - bytes * 2);
    return toLower(s);
}

int64_t timestampMs(const std::string& iso) {
    int64_t ms = parseIso8601(iso);
    return ms > 0 ? ms : nowMillis();
}

bool shouldExport(const Json& req, const Json& resp) {
    if (req.value("mocked", false)) return ConfigManager::instance().getBool("otlp.exportMocks", false);
    if (req.value("replayed", false)) return ConfigManager::instance().getBool("otlp.exportReplays", false);
    return true;
}

} // namespace

OtlpExporter& OtlpExporter::instance() {
    static OtlpExporter inst;
    return inst;
}

std::string OtlpExporter::name() const { return "otlp_exporter"; }

void OtlpExporter::start() {
    if (running_.exchange(true)) return;
    worker_ = std::thread([this] { loop(); });
    EventBus::instance().addAsyncListener([](const std::string& kind, const Json& data) {
        if (kind != "request.completed") return;
        std::string id = data.value("requestId", "");
        if (!id.empty()) OtlpExporter::instance().enqueue(id, data);
    });
    Logger::instance().info("otlp", "OTLP exporter started");
}

void OtlpExporter::stop() {
    if (!running_.exchange(false)) return;
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    Logger::instance().info("otlp", "OTLP exporter stopped");
}

void OtlpExporter::enqueue(const std::string& requestId, const Json& event) {
    if (requestId.empty() || !DatabaseManager::instance().isOpen()) return;
    auto req = RequestStore::instance().getRequest(requestId, false);
    if (req.is_null()) return;
    auto resp = RequestStore::instance().getResponseForRequest(requestId);
    if (!shouldExport(req, resp)) return;
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT OR IGNORE INTO otel_export_queue "
        "(id,request_id,event_json,status,attempts,next_attempt_at,last_error,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        {requestId + ":otlp", requestId, event.dump(), "queued", 0, "", "", now, now});
    {
        std::lock_guard<std::mutex> lk(mu_);
        queuedCount_.store((int)DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS c FROM otel_export_queue WHERE status IN ('queued','failed')")
            .value("c", 0));
    }
    cv_.notify_one();
}

int OtlpExporter::flushOnce() {
    if (!ConfigManager::instance().getBool("otlp.enabled", false)) return 0;
    std::string endpoint = trim(ConfigManager::instance().getString("otlp.endpoint", ""));
    if (endpoint.empty()) return 0;
    int batchSize = ConfigManager::instance().getInt("otlp.batchSize", 50);
    if (batchSize < 1) batchSize = 1;
    if (batchSize > 500) batchSize = 500;

    std::string now = iso8601Now();
    auto rows = DatabaseManager::instance().query(
        "SELECT id,request_id FROM otel_export_queue "
        "WHERE status IN ('queued','failed') AND (next_attempt_at='' OR next_attempt_at<=?) "
        "ORDER BY created_at ASC LIMIT ?", {now, batchSize});
    if (rows.empty()) {
        queuedCount_.store(0);
        return 0;
    }

    std::vector<std::string> ids;
    for (const auto& r : rows) ids.push_back(r.value("request_id", ""));
    Json payload = buildPayload(ids, ConfigManager::instance().getString("otlp.serviceName", "agentlens"));
    for (auto& rs : payload["resourceSpans"]) {
        for (auto& ss : rs["scopeSpans"]) {
            for (auto& span : ss["spans"]) {
                auto attributes = span.value("attributes", Json::array());
                if (ConfigManager::instance().getBool("otlp.maskSensitive", true)) {
                    span["attributes"] = SensitiveFilter::instance().applyRules(
                        SensitiveFilter::instance().maskJson(attributes), "export");
                }
            }
        }
    }

    UpstreamRequest ureq;
    ureq.method = "POST";
    ureq.url = endpoint;
    ureq.body = payload.dump();
    ureq.timeoutMs = ConfigManager::instance().getInt("otlp.timeoutMs", 10000);
    ureq.headers.emplace_back("Content-Type", "application/json");
    ureq.headers.emplace_back("Accept", "application/json");
    for (const auto& kv : configuredHeaders()) ureq.headers.push_back(kv);
    ureq.tlsVerify = ConfigManager::instance().getBool("otlp.tlsVerify", true);

    UpstreamResponse uresp = UpstreamClient::instance().send(ureq);
    bool ok = uresp.statusCode >= 200 && uresp.statusCode < 300 && uresp.error.empty();
    int maxRetries = ConfigManager::instance().getInt("otlp.maxRetries", 5);
    if (maxRetries < 0) maxRetries = 0;
    std::string error = ok ? "" : (uresp.error.empty() ? "HTTP " + std::to_string(uresp.statusCode) : uresp.error);
    std::string stamp = iso8601Now();

    for (const auto& r : rows) {
        std::string id = r.value("id", "");
        int attempts = r.value("attempts", 0) + 1;
        if (ok) {
            DatabaseManager::instance().execute(
                "UPDATE otel_export_queue SET status='done',attempts=?,last_error='',updated_at=? WHERE id=?",
                {attempts, stamp, id});
            continue;
        }
        std::string state = "failed";
        std::string next = stamp;
        if (attempts <= maxRetries) {
            int64_t backoffMs = 1000LL << std::min(attempts - 1, 10);
            next = iso8601(nowMillis() + backoffMs);
        } else {
            state = "dropped";
        }
        DatabaseManager::instance().execute(
            "UPDATE otel_export_queue SET status=?,attempts=?,next_attempt_at=?,last_error=?,updated_at=? WHERE id=?",
            {state, attempts, next, error, stamp, id});
    }

    {
        {
            std::lock_guard<std::mutex> lk(lastErrorMu_);
            if (ok) {
                lastExportMs_.store(nowMillis());
                lastError_.clear();
            } else {
                lastError_ = error;
                NotificationManager::instance().publishDeduped(
                    "otlp.export.failed", 300, "otlp", "medium",
                    "OTLP export failed", error, "otlp", "");
            }
        }
        queuedCount_.store((int)DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS c FROM otel_export_queue WHERE status IN ('queued','failed')")
            .value("c", 0));
    }
    return (int)rows.size();
}

Json OtlpExporter::buildPayload(const std::vector<std::string>& requestIds,
                                const std::string& serviceName) {
    Json scopeSpan;
    scopeSpan["scope"] = {{"name", "agentlens"}};
    scopeSpan["spans"] = Json::array();

    for (const auto& id : requestIds) {
        Json req = RequestStore::instance().getRequest(id, false);
        if (req.is_null()) continue;
        Json resp = RequestStore::instance().getResponseForRequest(id);
        int64_t startMs = timestampMs(req.value("createdAt", ""));
        int64_t durationMs = 0;
        if (!resp.is_null()) durationMs = resp.value("latencyMs", req.value("latencyMs", 0));
        else durationMs = req.value("latencyMs", 0);
        if (durationMs < 0) durationMs = 0;
        int64_t endMs = startMs + durationMs;

        Json span;
        span["traceId"] = normalizedId(req.value("traceId", ""), 16);
        span["spanId"] = normalizedId(req.value("spanId", id), 8);
        std::string parent = req.value("parentSpanId", "");
        if (!parent.empty()) span["parentSpanId"] = normalizedId(parent, 8);
        span["name"] = req.value("method", std::string("GET")) + " " + req.value("path", std::string());
        span["kind"] = 3; // SPAN_KIND_SERVER
        span["startTimeUnixNano"] = std::to_string(startMs * 1000000LL);
        span["endTimeUnixNano"] = std::to_string(endMs * 1000000LL);
        Json attrs = Json::array();
        attrs.push_back(attribute("request.id", id));
    static const char* keys[] = {"projectId", "sessionId", "taskId", "model", "providerId", "protocol", "state", "error"};
    for (const char* key : keys) {
        std::string v = req.value(key, std::string());
            if (!v.empty()) attrs.push_back(attribute(std::string("agentlens.") + key, v));
        }
        attrs.push_back(attribute("agentlens.mocked", req.value("mocked", false)));
        attrs.push_back(attribute("agentlens.replayed", req.value("replayed", false)));
        if (!resp.is_null()) {
            attrs.push_back(attribute("http.status_code", resp.value("statusCode", 0)));
            attrs.push_back(attribute("agentlens.ttft_ms", resp.value("ttftMs", 0)));
            Json usage = resp.value("usage", Json::object());
            if (usage.is_object()) {
                for (auto it = usage.begin(); it != usage.end(); ++it) {
                    if (it.value().is_number()) attrs.push_back(attribute("agentlens.token." + it.key(), it.value()));
                }
            }
        }
        span["attributes"] = attrs;
        span["status"] = {{"code", req.value("state", std::string()) == "FAILED" ? 2 : 1}};
        scopeSpan["spans"].push_back(span);
    }

    Json resource;
    resource["attributes"] = Json::array({attribute("service.name", serviceName)});
    Json rs;
    rs["resource"] = resource;
    rs["scopeSpans"] = Json::array({scopeSpan});
    Json out;
    out["resourceSpans"] = Json::array({rs});
    return out;
}

Json OtlpExporter::status() const {
    Json out;
    out["enabled"] = ConfigManager::instance().getBool("otlp.enabled", false);
    out["endpointConfigured"] = !ConfigManager::instance().getString("otlp.endpoint", "").empty();
    out["queued"] = queuedCount_.load();
    int64_t last = lastExportMs_.load();
    out["lastExportAt"] = last > 0 ? iso8601(last) : "";
    std::lock_guard<std::mutex> lk(lastErrorMu_);
    out["lastError"] = lastError_;
    return out;
}

Json OtlpExporter::testEndpoint() {
    std::string endpoint = trim(ConfigManager::instance().getString("otlp.endpoint", ""));
    if (endpoint.empty()) return Json{{"ok", false}, {"error", "endpoint is not configured"}};
    UpstreamRequest ureq;
    ureq.method = "POST";
    ureq.url = endpoint;
    ureq.headers.emplace_back("Content-Type", "application/json");
    ureq.headers.emplace_back("Accept", "application/json");
    for (const auto& kv : configuredHeaders()) ureq.headers.push_back(kv);
    ureq.timeoutMs = ConfigManager::instance().getInt("otlp.timeoutMs", 10000);
    ureq.tlsVerify = ConfigManager::instance().getBool("otlp.tlsVerify", true);
    Json probe = {{"resourceSpans", Json::array()}};
    ureq.body = probe.dump();
    UpstreamResponse uresp = UpstreamClient::instance().send(ureq);
    bool ok = uresp.statusCode >= 200 && uresp.statusCode < 300 && uresp.error.empty();
    Json out;
    out["ok"] = ok;
    out["statusCode"] = uresp.statusCode;
    out["error"] = ok ? "" : (uresp.error.empty() ? "unexpected HTTP status" : uresp.error);
    return out;
}

void OtlpExporter::loop() {
    int interval = ConfigManager::instance().getInt("otlp.flushIntervalSeconds", 5);
    if (interval < 1) interval = 1;
    while (running_.load()) {
        try { flushOnce(); }
        catch (const std::exception& ex) {
            Logger::instance().warn("otlp", std::string("flush failed: ") + ex.what());
        }
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait_for(lk, std::chrono::seconds(interval), [this] { return !running_.load(); });
    }
}

} // namespace agentlens
