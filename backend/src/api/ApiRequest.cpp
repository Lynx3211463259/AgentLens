#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"

namespace agentlens {
namespace api {

void registerRequestRoutes(httplib::Server& svr) {
    // List with filters
    svr.Get("/api/v1/requests", [](const httplib::Request& req, httplib::Response& res) {
        Json f = Json::object();
        auto put = [&](const char* q, const char* k) {
            if (req.has_param(q)) f[k] = req.get_param_value(q);
        };
        put("projectId", "projectId");
        put("model", "model");
        put("providerId", "providerId");
        put("status", "status");
        put("state", "state");
        put("agentSource", "agentSource");
        put("traceId", "traceId");
        put("sessionId", "sessionId");
        put("protocol", "protocol");
        put("query", "query");
        put("from", "from");
        put("to", "to");
        if (req.has_param("stream")) f["stream"] = queryBool(req, "stream");
        if (req.has_param("intercepted")) f["intercepted"] = queryBool(req, "intercepted");
        if (req.has_param("modified")) f["modified"] = queryBool(req, "modified");
        if (req.has_param("mocked")) f["mocked"] = queryBool(req, "mocked");
        if (req.has_param("replayed")) f["replayed"] = queryBool(req, "replayed");
        if (req.has_param("failed")) f["failed"] = queryBool(req, "failed");
        f["limit"] = queryInt(req, "limit", 50);
        f["offset"] = queryInt(req, "offset", 0);
        int total = RequestStore::instance().countRequests(f);
        Json arr = RequestStore::instance().listRequests(f);
        jsonOk(res, Json{{"items", arr}, {"total", total}, {"limit", f["limit"]}, {"offset", f["offset"]}});
    });

    // Detail
    svr.Get(R"(/api/v1/requests/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json r = RequestStore::instance().getRequest(req.matches[1], true);
        if (r.is_null()) { jsonError(res, 404, "request not found", "not_found"); return; }
        Json resp = RequestStore::instance().getResponseForRequest(req.matches[1]);
        r["response"] = resp;
        jsonOk(res, r);
    });

    // Versions
    svr.Get(R"(/api/v1/requests/([^/]+)/versions)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, RequestStore::instance().listRequestVersions(req.matches[1]));
    });

    svr.Post(R"(/api/v1/requests/([^/]+)/versions)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        RequestStore::instance().addRequestVersion(req.matches[1], b.value("body", ""),
                                                   b.value("note", "manual"));
        jsonOk(res, RequestStore::instance().listRequestVersions(req.matches[1]));
    });

    // Update body
    svr.Put(R"(/api/v1/requests/([^/]+)/body)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string body = b.value("body", "");
        RequestStore::instance().updateRequestBodies(req.matches[1], body, true);
        RequestStore::instance().addRequestVersion(req.matches[1], body, "edited");
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RequestEdit, "request", req.matches[1], Json::object());
        jsonOk(res, RequestStore::instance().getRequest(req.matches[1], true));
    });

    // Tags / note
    svr.Post(R"(/api/v1/requests/([^/]+)/tags)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        RequestStore::instance().addTagToRequest(req.matches[1], b.value("tag", ""));
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Put(R"(/api/v1/requests/([^/]+)/note)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        DatabaseManager::instance().execute("UPDATE requests SET note=? WHERE id=?",
                                            {b.value("note", ""), req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Delete(R"(/api/v1/requests/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = RequestStore::instance().deleteRequest(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::RequestDelete, "request", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    // Tags list
    svr.Get("/api/v1/tags", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, RequestStore::instance().listTags());
    });

    // Response versioning
    svr.Get(R"(/api/v1/responses/([^/]+)/versions)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, RequestStore::instance().listResponseVersions(req.matches[1]));
    });

    svr.Post(R"(/api/v1/responses/([^/]+)/versions)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        RequestStore::instance().addResponseVersion(req.matches[1], b.value("body", ""),
                                                    b.value("note", "manual"));
        jsonOk(res, RequestStore::instance().listResponseVersions(req.matches[1]));
    });

    // ---- Interception control ----
    svr.Get("/api/v1/interceptions", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, Json{{"mode", interceptionModeToString(InterceptionQueue::instance().mode())},
                         {"pending", InterceptionQueue::instance().listPending()},
                         {"count", InterceptionQueue::instance().pendingCount()}});
    });

    svr.Post("/api/v1/interceptions/mode", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string m = b.value("mode", "auto");
        InterceptionQueue::instance().setMode(interceptionModeFromString(m));
        ConfigManager::instance().set("interception.mode", m);
        jsonOk(res, Json{{"ok", true}, {"mode", interceptionModeToString(InterceptionQueue::instance().mode())}});
    });

    svr.Post(R"(/api/v1/interceptions/([^/]+)/decide)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string decision = b.value("decision", "release");
        if (decision != "release" && decision != "block" && decision != "mock" && decision != "reject") {
            jsonError(res, 400, "decision must be release, block, mock or reject");
            return;
        }
        std::string body = b.value("body", "");
        Json mockResponse = b.value("mockResponse", Json::object());
        bool ok = InterceptionQueue::instance().decide(req.matches[1], decision, body, mockResponse);
        if (!ok) { jsonError(res, 404, "no pending interception for that request", "not_found"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::InterceptionDecide, "interception", req.matches[1],
            Json{{"decision", decision}});
        jsonOk(res, Json{{"ok", true}});
    });

    // Batch decisions: result is returned per request so the UI can show partial
    // success without reloading the whole queue.
    svr.Post("/api/v1/interceptions/batch-decide", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string decision = b.value("decision", "release");
        if (decision != "release" && decision != "block" && decision != "mock" && decision != "reject") {
            jsonError(res, 400, "decision must be release, block, mock or reject");
            return;
        }
        std::string body = b.value("body", "");
        Json mockResponse = b.value("mockResponse", Json::object());
        Json ids = b.value("requestIds", Json::array());
        if (!ids.is_array() || ids.empty()) {
            jsonError(res, 400, "requestIds must be a non-empty array");
            return;
        }
        Json results = Json::array();
        int okCount = 0;
        for (const auto& id : ids) {
            std::string rid = id.get<std::string>();
            bool ok = InterceptionQueue::instance().decide(rid, decision, body, mockResponse);
            results.push_back(Json{{"requestId", rid}, {"ok", ok}});
            if (ok) ++okCount;
        }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::InterceptionBatchDecide, "interception", "",
            Json{{"decision", decision}, {"ok", okCount}, {"failed", (int)ids.size() - okCount}});
        jsonOk(res, Json{{"results", results}, {"ok", okCount}, {"failed", (int)ids.size() - okCount}});
    });

    // Select all pending ids matching optional filters (model / path substring).
    svr.Post("/api/v1/interceptions/batch-select", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string model = b.value("model", "");
        std::string path = b.value("path", "");
        Json pending = InterceptionQueue::instance().listPending();
        Json ids = Json::array();
        for (const auto& p : pending) {
            if (!model.empty() && p.value("model", "").find(model) == std::string::npos) continue;
            if (!path.empty() && p.value("path", "").find(path) == std::string::npos) continue;
            ids.push_back(p.value("id", ""));
        }
        jsonOk(res, Json{{"requestIds", ids}, {"count", ids.size()}});
    });

    svr.Post("/api/v1/interceptions/cancel-all", [](const httplib::Request& req, httplib::Response& res) {
        int count = InterceptionQueue::instance().pendingCount();
        InterceptionQueue::instance().cancelAll();
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::InterceptionCancel, "interception", "", Json{{"count", count}});
        jsonOk(res, Json{{"ok", true}, {"count", count}});
    });
}

} // namespace api
} // namespace agentlens
