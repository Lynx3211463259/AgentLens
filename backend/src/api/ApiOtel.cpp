#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/tracing/OtlpExporter.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

namespace {

Json queueRow(const Json& r) {
    Json out;
    out["id"] = r.value("id", "");
    out["requestId"] = r.value("request_id", "");
    out["status"] = r.value("status", "queued");
    out["attempts"] = r.value("attempts", 0);
    out["nextAttemptAt"] = r.value("next_attempt_at", "");
    out["lastError"] = r.value("last_error", "");
    out["createdAt"] = r.value("created_at", "");
    out["updatedAt"] = r.value("updated_at", "");
    return out;
}

} // namespace

void registerOtelRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/otlp/status", [](const httplib::Request&, httplib::Response& res) {
        Json out = OtlpExporter::instance().status();
        out["batchSize"] = ConfigManager::instance().getInt("otlp.batchSize", 50);
        out["flushIntervalSeconds"] = ConfigManager::instance().getInt("otlp.flushIntervalSeconds", 5);
        out["maxRetries"] = ConfigManager::instance().getInt("otlp.maxRetries", 5);
        jsonOk(res, out);
    });

    svr.Post("/api/v1/otlp/test", [](const httplib::Request& req, httplib::Response& res) {
        Json r = OtlpExporter::instance().testEndpoint();
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "otlp.test", "otlp", "", Json{{"ok", r.value("ok", false)}});
        jsonOk(res, r, r.value("ok", false) ? 502 : 200);
    });

    svr.Get("/api/v1/otlp/queue", [](const httplib::Request& req, httplib::Response& res) {
        int limit = queryInt(req, "limit", 50);
        if (limit < 1) limit = 50;
        if (limit > 200) limit = 200;
        std::string status = queryStr(req, "status");
        std::vector<Json> params = {limit};
        std::string sql = "SELECT * FROM otel_export_queue";
        if (!status.empty()) { sql += " WHERE status=?"; params.insert(params.begin(), status); }
        sql += " ORDER BY created_at DESC LIMIT ?";
        auto rows = DatabaseManager::instance().query(sql, params);
        Json arr = Json::array();
        for (const auto& r : rows) arr.push_back(queueRow(r));
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/otlp/flush", [](const httplib::Request& req, httplib::Response& res) {
        int attempted = OtlpExporter::instance().flushOnce();
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "otlp.flush", "otlp", "", Json{{"attempted", attempted}});
        jsonOk(res, Json{{"ok", true}, {"attempted", attempted}});
    });

    svr.Post("/api/v1/otlp/retry", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute(
            "UPDATE otel_export_queue SET status='queued',next_attempt_at='',attempts=0,updated_at=? "
            "WHERE status IN ('failed','dropped')", {iso8601Now()});
        jsonOk(res, Json{{"ok", true}});
    });
}

} // namespace api
} // namespace agentlens
