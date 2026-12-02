#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/tracing/TraceManager.h"

namespace agentlens {
namespace api {

void registerTraceRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/traces", [](const httplib::Request& req, httplib::Response& res) {
        Json f = Json::object();
        if (req.has_param("projectId")) f["projectId"] = req.get_param_value("projectId");
        f["limit"] = queryInt(req, "limit", 50);
        f["offset"] = queryInt(req, "offset", 0);
        jsonOk(res, TraceManager::instance().listTraces(f));
    });

    svr.Get(R"(/api/v1/traces/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json t = TraceManager::instance().getTrace(req.matches[1]);
        if (t.is_null()) { jsonError(res, 404, "trace not found", "not_found"); return; }
        jsonOk(res, t);
    });

    svr.Get(R"(/api/v1/requests/([^/]+)/trace)", [](const httplib::Request& req, httplib::Response& res) {
        Json t = TraceManager::instance().getTraceByRequest(req.matches[1]);
        if (t.is_null()) { jsonError(res, 404, "no trace for request", "not_found"); return; }
        jsonOk(res, t);
    });
}

} // namespace api
} // namespace agentlens
