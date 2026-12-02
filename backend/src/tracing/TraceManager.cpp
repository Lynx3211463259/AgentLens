#include "agentlens/tracing/TraceManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {

TraceManager& TraceManager::instance() {
    static TraceManager inst;
    return inst;
}

void TraceManager::ensureTrace(const std::string& traceId, const std::string& rootRequestId) {
    if (traceId.empty()) return;
    auto row = DatabaseManager::instance().queryOne("SELECT id FROM traces WHERE id=?", {traceId});
    if (!row.is_null()) return;
    DatabaseManager::instance().execute(
        "INSERT INTO traces (id, root_span_id, status, started_at) VALUES (?,?,?,?)",
        {traceId, rootRequestId, "running", iso8601Now()});
}

void TraceManager::recordRequestSpan(const std::string& traceId, const std::string& requestId,
                                     const std::string& parentSpanId, const std::string& spanId,
                                     const std::string& name, int64_t startMs, int64_t endMs,
                                     const std::string& status, const Json& attributes) {
    if (traceId.empty() || spanId.empty()) return;
    ensureTrace(traceId, spanId);
    auto existing = DatabaseManager::instance().queryOne(
        "SELECT id FROM trace_spans WHERE id=?", {spanId});
    std::string startIso = startMs > 0 ? iso8601(startMs) : iso8601Now();
    std::string endIso = endMs > 0 ? iso8601(endMs) : "";
    if (existing.is_null()) {
        DatabaseManager::instance().execute(
            "INSERT INTO trace_spans (id, trace_id, parent_span_id, request_id, name, kind, "
            "started_at, ended_at, status, attributes_json) VALUES (?,?,?,?,?,?,?,?,?,?)",
            {spanId, traceId, parentSpanId, requestId, name, "llm", startIso, endIso,
             status, attributes.dump()});
    } else {
        DatabaseManager::instance().execute(
            "UPDATE trace_spans SET status=?, ended_at=? WHERE id=?",
            {status, endIso, spanId});
    }
    if (!endIso.empty()) {
        DatabaseManager::instance().execute(
            "UPDATE traces SET ended_at=?, status=? WHERE id=? AND (ended_at='' OR ended_at IS NULL)",
            {endIso, status == "error" ? "error" : "completed", traceId});
    }
}

void TraceManager::recordEvent(const std::string& traceId, const std::string& spanId,
                               const std::string& kind, const Json& data) {
    if (traceId.empty()) return;
    DatabaseManager::instance().execute(
        "INSERT INTO trace_events (id, trace_id, span_id, kind, data_json, created_at) VALUES (?,?,?,?,?,?)",
        {generateId("tev"), traceId, spanId, kind, data.dump(), iso8601Now()});
}

Json TraceManager::listTraces(const Json& filters) {
    std::vector<Json> params;
    std::string where;
    if (filters.contains("projectId") && filters["projectId"].is_string() &&
        !filters["projectId"].get<std::string>().empty()) {
        where = " WHERE t.id IN (SELECT trace_id FROM requests WHERE project_id=?)";
        params.push_back(filters["projectId"]);
    }
    int limit = filters.value("limit", 50);
    int offset = filters.value("offset", 0);
    if (limit > 500) limit = 500;
    std::string sql =
        "SELECT t.*, "
        "(SELECT COUNT(*) FROM requests r WHERE r.trace_id=t.id) AS request_count "
        "FROM traces t" + where + " ORDER BY t.started_at DESC LIMIT ? OFFSET ?";
    params.push_back(limit);
    params.push_back(offset);
    auto rows = DatabaseManager::instance().query(sql, params);
    Json out = Json::array();
    for (const auto& r : rows) {
        out.push_back({{"id", r.value("id", "")},
                       {"rootSpanId", r.value("root_span_id", "")},
                       {"status", r.value("status", "")},
                       {"startedAt", r.value("started_at", "")},
                       {"endedAt", r.value("ended_at", "")},
                       {"requestCount", r.value("request_count", 0)}});
    }
    return out;
}

Json TraceManager::getTrace(const std::string& traceId) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM traces WHERE id=?", {traceId});
    if (row.is_null()) return Json();
    Json out;
    out["id"] = row.value("id", "");
    out["rootSpanId"] = row.value("root_span_id", "");
    out["status"] = row.value("status", "");
    out["startedAt"] = row.value("started_at", "");
    out["endedAt"] = row.value("ended_at", "");

    auto spans = DatabaseManager::instance().query(
        "SELECT * FROM trace_spans WHERE trace_id=? ORDER BY started_at ASC", {traceId});
    Json spansArr = Json::array();
    for (const auto& s : spans) {
        Json attrs = Json::object();
        try { attrs = Json::parse(s.value("attributes_json", "{}")); } catch (...) {}
        spansArr.push_back({{"id", s.value("id", "")},
                            {"parentSpanId", s.value("parent_span_id", "")},
                            {"requestId", s.value("request_id", "")},
                            {"name", s.value("name", "")},
                            {"kind", s.value("kind", "")},
                            {"status", s.value("status", "")},
                            {"startedAt", s.value("started_at", "")},
                            {"endedAt", s.value("ended_at", "")},
                            {"attributes", attrs}});
    }
    out["spans"] = spansArr;

    auto events = DatabaseManager::instance().query(
        "SELECT * FROM trace_events WHERE trace_id=? ORDER BY created_at ASC", {traceId});
    Json evArr = Json::array();
    for (const auto& e : events) {
        Json data = Json::object();
        try { data = Json::parse(e.value("data_json", "{}")); } catch (...) {}
        evArr.push_back({{"id", e.value("id", "")},
                         {"spanId", e.value("span_id", "")},
                         {"kind", e.value("kind", "")},
                         {"data", data},
                         {"createdAt", e.value("created_at", "")}});
    }
    out["events"] = evArr;
    return out;
}

Json TraceManager::getTraceByRequest(const std::string& requestId) {
    auto row = DatabaseManager::instance().queryOne(
        "SELECT trace_id FROM requests WHERE id=?", {requestId});
    if (row.is_null()) return Json();
    std::string traceId = row.value("trace_id", "");
    if (traceId.empty()) return Json();
    return getTrace(traceId);
}

} // namespace agentlens
