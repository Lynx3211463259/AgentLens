#include "agentlens/replay/ReplayManager.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/core/Logger.h"

namespace agentlens {

ReplayManager& ReplayManager::instance() {
    static ReplayManager inst;
    return inst;
}

Json ReplayManager::diffResponses(const std::string& before, const std::string& after) {
    Json diff = Json::object();
    diff["identical"] = (before == after);
    diff["beforeLength"] = (int)before.size();
    diff["afterLength"] = (int)after.size();
    Json beforeJson = parseJsonOrNull(before);
    Json afterJson = parseJsonOrNull(after);
    if (!beforeJson.is_null() && !afterJson.is_null()) {
        auto entries = jsonDiff(beforeJson, afterJson);
        Json arr = Json::array();
        for (const auto& e : entries) {
            arr.push_back({{"path", e.path}, {"kind", e.kind}, {"before", e.before}, {"after", e.after}});
        }
        diff["json"] = arr;
        diff["changeCount"] = (int)entries.size();
    } else {
        diff["json"] = Json::array();
        diff["changeCount"] = before == after ? 0 : 1;
    }
    return diff;
}

Json ReplayManager::replayRequest(const std::string& sourceRequestId, const Json& options) {
    Json result = Json::object();
    Json src = RequestStore::instance().getRequest(sourceRequestId, true);
    if (src.is_null()) {
        result["error"] = "source request not found";
        return result;
    }
    std::string path = src.value("path", "/v1/chat/completions");
    std::string body = src.value("body", "{}");

    ProxyEngine::ReplayOptions opts;
    opts.modelOverride = options.value("model", "");
    opts.providerIdOverride = options.value("providerId", "");
    opts.bodyOverride = options.value("body", "");
    opts.stream = options.value("stream", false);
    opts.projectId = src.value("projectId", "");
    opts.replayOfRequestId = sourceRequestId;
    opts.experimentId = options.value("experimentId", "");
    opts.groupId = options.value("groupId", "");

    Json meta;
    ProxyResult res = ProxyEngine::instance().replay(path, body, opts, meta);

    // Compare with original response if present.
    Json origResp = RequestStore::instance().getResponseForRequest(sourceRequestId);
    std::string origBody = origResp.is_null() ? "" : origResp.value("body", "");
    result["diff"] = diffResponses(origBody, res.body);
    result["requestId"] = meta.value("requestId", "");
    result["statusCode"] = meta.value("statusCode", res.statusCode);
    result["latencyMs"] = meta.value("latencyMs", 0);
    result["ttftMs"] = meta.value("ttftMs", 0);
    result["model"] = meta.value("model", "");
    result["providerId"] = meta.value("providerId", "");
    result["outputText"] = meta.value("outputText", "");
    result["usage"] = meta.value("usage", Json::object());
    result["finishReason"] = meta.value("finishReason", "");
    result["toolCalls"] = meta.value("toolCalls", Json::array());
    result["error"] = meta.value("error", "");
    result["sourceRequestId"] = sourceRequestId;
    return result;
}

Json ReplayManager::replayBatch(const Json& options) {
    std::string jobId = generateId("replayjob");
    return replayBatchInto(options, jobId);
}

Json ReplayManager::replayBatchInto(const Json& options, const std::string& jobId) {
    std::string now = iso8601Now();
    Json ids = options.value("requestIds", Json::array());
    std::string projectId = options.value("projectId", "");

    // If no explicit ids, resolve from filters.
    std::vector<std::string> targets;
    if (ids.is_array() && !ids.empty()) {
        for (const auto& id : ids) if (id.is_string()) targets.push_back(id.get<std::string>());
    } else {
        Json filters;
        filters["projectId"] = projectId;
        filters["limit"] = options.value("limit", 20);
        Json reqs = RequestStore::instance().listRequests(filters);
        for (const auto& r : reqs) targets.push_back(r.value("id", ""));
    }

    Json existing = DatabaseManager::instance().queryOne("SELECT id FROM replay_jobs WHERE id=?", {jobId});
    if (existing.is_null()) {
        DatabaseManager::instance().execute(
            "INSERT INTO replay_jobs (id, project_id, name, source_request_id, mode, status, config_json, "
            "total, done, failed, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
            {jobId, projectId, options.value("name", "Batch replay"), "",
             options.value("mode", "as_is"), "running", options.dump(), (int)targets.size(), 0, 0, now, now});
    } else {
        DatabaseManager::instance().execute(
            "UPDATE replay_jobs SET total=?, config_json=?, updated_at=? WHERE id=?",
            {(int)targets.size(), options.dump(), now, jobId});
    }

    int done = 0, failed = 0;
    for (const auto& rid : targets) {
        Json r = replayRequest(rid, options);
        bool ok = r.value("error", "").empty() && r.value("statusCode", 0) > 0 &&
                  r.value("statusCode", 0) < 400;
        if (ok) done++; else failed++;
        std::string rnow = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO replay_results (id, job_id, source_request_id, request_id, response_id, model, "
            "provider_id, status, latency_ms, tokens_json, cost, output_text, diff_json, error, created_at) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            {generateId("replayres"), jobId, rid, r.value("requestId", ""), "",
             r.value("model", ""), r.value("providerId", ""),
             ok ? "ok" : "failed", r.value("latencyMs", 0),
             r.value("usage", Json::object()).dump(), 0.0,
             r.value("outputText", ""), r.value("diff", Json::object()).dump(),
             r.value("error", ""), rnow});
    }
    DatabaseManager::instance().execute(
        "UPDATE replay_jobs SET status=?, done=?, failed=?, updated_at=? WHERE id=?",
        {failed == 0 ? "completed" : "completed_with_errors", done, failed, iso8601Now(), jobId});
    return getJob(jobId);
}

Json ReplayManager::listJobs(int limit, int offset) {
    if (limit > 200) limit = 200;
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM replay_jobs ORDER BY created_at DESC LIMIT ? OFFSET ?", {limit, offset});
    Json out = Json::array();
    for (const auto& r : rows) {
        out.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                       {"name", r.value("name", "")}, {"mode", r.value("mode", "")},
                       {"status", r.value("status", "")}, {"total", r.value("total", 0)},
                       {"done", r.value("done", 0)}, {"failed", r.value("failed", 0)},
                       {"createdAt", r.value("created_at", "")}});
    }
    return out;
}

Json ReplayManager::getJob(const std::string& jobId) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM replay_jobs WHERE id=?", {jobId});
    if (row.is_null()) return Json();
    Json job;
    job["id"] = row.value("id", "");
    job["projectId"] = row.value("project_id", "");
    job["name"] = row.value("name", "");
    job["mode"] = row.value("mode", "");
    job["status"] = row.value("status", "");
    job["total"] = row.value("total", 0);
    job["done"] = row.value("done", 0);
    job["failed"] = row.value("failed", 0);
    job["createdAt"] = row.value("created_at", "");
    auto results = DatabaseManager::instance().query(
        "SELECT * FROM replay_results WHERE job_id=? ORDER BY created_at ASC", {jobId});
    Json arr = Json::array();
    for (const auto& r : results) {
        Json diff = Json::object();
        try { diff = Json::parse(r.value("diff_json", "{}")); } catch (...) {}
        Json tokens = Json::object();
        try { tokens = Json::parse(r.value("tokens_json", "{}")); } catch (...) {}
        arr.push_back({{"id", r.value("id", "")}, {"sourceRequestId", r.value("source_request_id", "")},
                       {"requestId", r.value("request_id", "")}, {"model", r.value("model", "")},
                       {"providerId", r.value("provider_id", "")}, {"status", r.value("status", "")},
                       {"latencyMs", r.value("latency_ms", 0)}, {"tokens", tokens},
                       {"outputText", r.value("output_text", "")}, {"diff", diff},
                       {"error", r.value("error", "")}});
    }
    job["results"] = arr;
    return job;
}

} // namespace agentlens
