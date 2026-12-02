#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"

namespace agentlens {
namespace api {

namespace {

Json toolCallRow(const Json& row) {
    Json out;
    out["id"] = row.value("id", "");
    out["requestId"] = row.value("request_id", "");
    out["responseId"] = row.value("response_id", "");
    out["traceId"] = row.value("trace_id", "");
    out["toolCallId"] = row.value("tool_call_id", "");
    out["name"] = row.value("name", "");
    out["arguments"] = parseJsonOrDefault(row.value("arguments_text", "{}"), Json::object());
    out["argumentsText"] = row.value("arguments_text", "");
    out["model"] = row.value("model", "");
    out["createdAt"] = row.value("created_at", "");
    out["sessionId"] = row.value("session_id", "");
    out["projectId"] = row.value("project_id", "");
    out["path"] = row.value("path", "");
    bool hasResult = row.contains("result_text") && !row["result_text"].is_null();
    out["result"] = hasResult ? Json(row.value("result_text", "")) : Json();
    out["hasResult"] = hasResult;
    return out;
}

Json queryToolCalls(const httplib::Request& req, const std::string& fixedRequestId) {
    std::vector<Json> params;
    std::vector<std::string> clauses;
    if (!fixedRequestId.empty()) {
        clauses.push_back("tc.request_id = ?");
        params.push_back(fixedRequestId);
    }
    auto addStr = [&](const char* q, const char* col) {
        std::string v = queryStr(req, q);
        if (!v.empty()) { clauses.push_back(std::string(col) + " = ?"); params.push_back(v); }
    };
    addStr("name", "tc.name");
    addStr("model", "tc.model");
    addStr("requestId", "tc.request_id");
    addStr("sessionId", "r.session_id");
    addStr("toolCallId", "tc.tool_call_id");
    std::string where = clauses.empty() ? "" : " WHERE " + join(clauses, " AND ");
    int limit = queryInt(req, "limit", 50);
    if (limit < 1 || limit > 500) limit = 50;
    int offset = queryInt(req, "offset", 0);
    if (offset < 0) offset = 0;

    auto& db = DatabaseManager::instance();
    std::string countSql =
        "SELECT COUNT(*) AS c FROM tool_calls tc LEFT JOIN requests r ON r.id=tc.request_id" + where;
    int total = db.queryOne(countSql, params).value("c", 0);
    std::vector<Json> qp = params;
    qp.push_back(limit);
    qp.push_back(offset);
    auto rows = db.query(
        "SELECT tc.*, r.session_id, r.project_id, r.path, tr.result_text "
        "FROM tool_calls tc LEFT JOIN requests r ON r.id=tc.request_id "
        "LEFT JOIN tool_call_results tr ON tr.request_id=tc.request_id AND tr.tool_call_id=tc.tool_call_id" +
        where + " ORDER BY tc.created_at DESC LIMIT ? OFFSET ?", qp);
    Json items = Json::array();
    for (const auto& row : rows) items.push_back(toolCallRow(row));
    return Json{{"items", items}, {"total", total}, {"limit", limit}, {"offset", offset}};
}

} // namespace

void registerToolRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/tool-calls", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, queryToolCalls(req, ""));
    });

    svr.Get(R"(/api/v1/requests/([^/]+)/tool-calls)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, queryToolCalls(req, req.matches[1]));
    });

    svr.Get(R"(/api/v1/tool-calls/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne(
            "SELECT tc.*, r.session_id, r.project_id, r.path, tr.result_text "
            "FROM tool_calls tc LEFT JOIN requests r ON r.id=tc.request_id "
            "LEFT JOIN tool_call_results tr ON tr.request_id=tc.request_id AND tr.tool_call_id=tc.tool_call_id "
            "WHERE tc.id=?", {req.matches[1]});
        if (row.is_null()) { jsonError(res, 404, "tool call not found", "not_found"); return; }
        jsonOk(res, toolCallRow(row));
    });
}

} // namespace api
} // namespace agentlens
