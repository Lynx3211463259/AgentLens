#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/RequestStore.h"

namespace agentlens {
namespace api {

void registerSearchRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/search", [](const httplib::Request& req, httplib::Response& res) {
        Json f = Json::object();
        auto put = [&](const char* q, const char* k) {
            if (req.has_param(q)) f[k] = req.get_param_value(q);
        };
        put("q", "q");
        put("query", "q");
        put("mode", "mode");
        put("projectId", "projectId");
        put("model", "model");
        put("providerId", "providerId");
        put("sessionId", "sessionId");
        put("state", "state");
        put("from", "from");
        put("to", "to");
        f["limit"] = queryInt(req, "limit", 50);
        f["offset"] = queryInt(req, "offset", 0);
        int total = 0;
        Json items = RequestStore::instance().searchRequests(f, total);
        jsonOk(res, Json{{"items", items}, {"total", total},
                         {"limit", f["limit"]}, {"offset", f["offset"]},
                         {"mode", f.value("mode", "text")}});
    });
}

} // namespace api
} // namespace agentlens
