#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/Scheduler.h"
#include "agentlens/replay/ReplayManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

void registerReplayRoutes(httplib::Server& svr) {
    // Replay a single stored request.
    svr.Post("/api/v1/replay", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string src = b.value("requestId", "");
        if (src.empty()) { jsonError(res, 400, "requestId is required", "validation_error"); return; }
        Json out = ReplayManager::instance().replayRequest(src, b);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RequestReplay, "request", src, Json::object());
        jsonOk(res, out);
    });

    // Batch replay
    svr.Post("/api/v1/replay/batch", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        // Heavy batch work runs on the managed worker pool; return a job id
        // immediately so the HTTP thread is never blocked.
        std::string jobId = generateId("replayjob");
        std::string now = iso8601Now();
        Json ids = b.value("requestIds", Json::array());
        Json targets = ids.is_array() && !ids.empty() ? ids : Json::array();
        DatabaseManager::instance().execute(
            "INSERT INTO replay_jobs (id, project_id, name, source_request_id, mode, status, config_json, "
            "total, done, failed, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
            {jobId, b.value("projectId", ""), b.value("name", "Batch replay"), "",
             b.value("mode", "as_is"), "queued", b.dump(), (int)targets.size(), 0, 0, now, now});
        Scheduler::instance().submit([b, jobId]() mutable {
            DatabaseManager::instance().execute(
                "UPDATE replay_jobs SET status='running', updated_at=? WHERE id=?", {iso8601Now(), jobId});
            ReplayManager::instance().replayBatchInto(b, jobId);
        });
        Json out = ReplayManager::instance().getJob(jobId);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ReplayBatch, "replay", jobId, Json::object());
        jsonOk(res, out, 202);
    });

    svr.Get("/api/v1/replay/jobs", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ReplayManager::instance().listJobs(queryInt(req, "limit", 50),
                                                       queryInt(req, "offset", 0)));
    });

    svr.Get(R"(/api/v1/replay/jobs/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json j = ReplayManager::instance().getJob(req.matches[1]);
        if (j.is_null()) { jsonError(res, 404, "job not found", "not_found"); return; }
        jsonOk(res, j);
    });
}

} // namespace api
} // namespace agentlens
