#include "agentlens/storage/RequestStore.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/core/Logger.h"

#include <cctype>

namespace agentlens {

RequestStore& RequestStore::instance() {
    static RequestStore inst;
    return inst;
}

void RequestStore::saveRequest(const RequestContext& ctx) {
    Json headersArr = Json::array();
    for (const auto& kv : ctx.headers) {
        headersArr.push_back({{"name", kv.first},
                              {"value", SensitiveFilter::instance().applyRulesToText(
                                  SensitiveFilter::instance().maskHeaderValue(kv.first, kv.second), "storage")}});
    }
    Json tags = ctx.tags;
    std::string now = iso8601(ctx.createdAt);
    // Upsert (not INSERT OR REPLACE): REPLACE deletes the old row and would
    // cascade-delete request_versions via the FK. ON CONFLICT UPDATE keeps the
    // row (and its versions) intact.
    DatabaseManager::instance().execute(
        "INSERT INTO requests (id, project_id, trace_id, span_id, parent_span_id, session_id, "
        "task_id, agent_source, method, path, protocol, provider_id, model, stream, headers_json, body_text, "
        "body_size, status, state, capture_mode, forward_status, intercepted, modified, mocked, replayed, "
        "replay_of, error, latency_ms, local_key_id, tags_json, note, created_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(id) DO UPDATE SET "
        "project_id=excluded.project_id, trace_id=excluded.trace_id, span_id=excluded.span_id, "
        "parent_span_id=excluded.parent_span_id, session_id=excluded.session_id, task_id=excluded.task_id, "
        "agent_source=excluded.agent_source, method=excluded.method, path=excluded.path, "
        "protocol=excluded.protocol, provider_id=excluded.provider_id, model=excluded.model, "
        "stream=excluded.stream, headers_json=excluded.headers_json, "
        "body_text=excluded.body_text, body_size=excluded.body_size, "
        "status=excluded.status, state=excluded.state, capture_mode=excluded.capture_mode, "
        "forward_status=excluded.forward_status, intercepted=excluded.intercepted, "
        "modified=excluded.modified, mocked=excluded.mocked, replayed=excluded.replayed, "
        "replay_of=excluded.replay_of, error=excluded.error, latency_ms=excluded.latency_ms, "
        "local_key_id=excluded.local_key_id, tags_json=excluded.tags_json, note=excluded.note, "
        "updated_at=excluded.updated_at",
        {ctx.id, ctx.projectId, ctx.traceId, ctx.spanId, ctx.parentSpanId, ctx.sessionId, ctx.taskId,
         ctx.agentSource, ctx.method, ctx.path, ctx.protocol, ctx.providerId, ctx.model,
         ctx.stream ? 1 : 0, headersArr.dump(), ctx.currentBody.empty() ? ctx.originalBody : ctx.currentBody,
         (int64_t)(ctx.currentBody.empty() ? ctx.originalBody.size() : ctx.currentBody.size()),
         stateToString(ctx.state), stateToString(ctx.state), ctx.captureMode, ctx.forwardStatus,
         ctx.intercepted ? 1 : 0, ctx.modified ? 1 : 0, ctx.mocked ? 1 : 0, ctx.replayed ? 1 : 0,
         ctx.replayOf, ctx.error, ctx.latencyMs, ctx.localKeyId, tags.dump(), ctx.note, now, now});
    // save original as version 1
    auto cnt = DatabaseManager::instance().queryOne(
        "SELECT COUNT(*) AS c FROM request_versions WHERE request_id=?", {ctx.id});
    if (cnt.value("c", 0) == 0) {
        addRequestVersion(ctx.id, ctx.originalBody, "original");
    }
}

void RequestStore::updateRequestState(const std::string& id, const std::string& state,
                                      const std::string& forwardStatus, const std::string& error) {
    updateRequestState(id, state, forwardStatus, error, -1);
}

void RequestStore::updateRequestState(const std::string& id, const std::string& state,
                                      const std::string& forwardStatus, const std::string& error,
                                      int64_t latencyMs) {
    std::vector<std::string> sets = {"state=?", "status=?"};
    std::vector<Json> params = {state, state};
    if (!forwardStatus.empty()) { sets.push_back("forward_status=?"); params.push_back(forwardStatus); }
    if (!error.empty()) { sets.push_back("error=?"); params.push_back(error); }
    if (latencyMs >= 0) { sets.push_back("latency_ms=?"); params.push_back((int64_t)latencyMs); }
    sets.push_back("updated_at=?");
    params.push_back(iso8601Now());
    params.push_back(id);
    DatabaseManager::instance().execute(
        "UPDATE requests SET " + join(sets, ", ") + " WHERE id=?", params);
}

void RequestStore::updateRequestBodies(const std::string& id, const std::string& body, bool modified) {
    DatabaseManager::instance().execute(
        "UPDATE requests SET body_text=?, body_size=?, modified=?, updated_at=? WHERE id=?",
        {body, (int64_t)body.size(), modified ? 1 : 0, iso8601Now(), id});
}

void RequestStore::addRequestVersion(const std::string& requestId, const std::string& body,
                                     const std::string& note) {
    auto cnt = DatabaseManager::instance().queryOne(
        "SELECT COALESCE(MAX(version_no),0) AS m FROM request_versions WHERE request_id=?", {requestId});
    int v = cnt.value("m", 0) + 1;
    DatabaseManager::instance().execute(
        "INSERT INTO request_versions (id, request_id, version_no, body_text, note, created_at) VALUES (?,?,?,?,?,?)",
        {generateId("rver"), requestId, v, body, note, iso8601Now()});
}

std::string RequestStore::saveResponse(const ResponseRecord& r) {
    std::string id = r.id.empty() ? generateId("resp") : r.id;
    Json headers = r.headers.is_array() ? r.headers : Json::array();
    DatabaseManager::instance().execute(
        "INSERT INTO responses (id, request_id, trace_id, status_code, headers_json, body_text, body_size, "
        "usage_json, finish_reason, model, provider_id, ttft_ms, latency_ms, stream, chunk_count, error, "
        "injected, modified, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, r.requestId, r.traceId, r.statusCode, headers.dump(), r.body, (int64_t)r.body.size(),
         r.usage.dump(), r.finishReason, r.model, r.providerId, r.ttftMs, r.latencyMs,
         r.stream ? 1 : 0, r.chunkCount, r.error, r.injected ? 1 : 0, r.modified ? 1 : 0,
         r.createdAt.empty() ? iso8601Now() : r.createdAt});
    return id;
}

void RequestStore::saveUsage(const std::string& requestId, const std::string& responseId,
                             const std::string& projectId, const std::string& providerId,
                             const std::string& model, const Json& tokens,
                             const std::string& tokenSource, double cost, const std::string& currency) {
    DatabaseManager::instance().execute(
        "INSERT INTO api_usage (id, request_id, response_id, project_id, provider_id, model, "
        "prompt_tokens, completion_tokens, total_tokens, cache_tokens, reasoning_tokens, token_source, "
        "cost, currency, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {generateId("usage"), requestId, responseId, projectId, providerId, model,
         tokens.value("inputTokens", 0), tokens.value("outputTokens", 0), tokens.value("totalTokens", 0),
         tokens.value("cacheTokens", 0), tokens.value("reasoningTokens", 0), tokenSource,
         cost, currency, iso8601Now()});
}

Json RequestStore::rowToRequest(const Json& row, bool includeBody) {
    Json r;
    r["id"] = row.value("id", "");
    r["projectId"] = row.value("project_id", "");
    r["traceId"] = row.value("trace_id", "");
    r["spanId"] = row.value("span_id", "");
    r["parentSpanId"] = row.value("parent_span_id", "");
    r["sessionId"] = row.value("session_id", "");
    r["taskId"] = row.value("task_id", "");
    r["agentSource"] = row.value("agent_source", "");
    r["method"] = row.value("method", "");
    r["path"] = row.value("path", "");
    r["protocol"] = row.value("protocol", "");
    r["providerId"] = row.value("provider_id", "");
    r["model"] = row.value("model", "");
    r["stream"] = row.value("stream", 0) != 0;
    r["headers"] = parseJsonOrDefault(row.value("headers_json", "[]"), Json::array());
    r["status"] = row.value("status", "");
    r["state"] = row.value("state", "");
    r["captureMode"] = row.value("capture_mode", "full");
    r["forwardStatus"] = row.value("forward_status", "");
    r["intercepted"] = row.value("intercepted", 0) != 0;
    r["modified"] = row.value("modified", 0) != 0;
    r["mocked"] = row.value("mocked", 0) != 0;
    r["replayed"] = row.value("replayed", 0) != 0;
    r["replayOf"] = row.value("replay_of", "");
    r["error"] = row.value("error", "");
    r["latencyMs"] = row.value("latency_ms", 0);
    r["localKeyId"] = row.value("local_key_id", "");
    r["tags"] = parseJsonOrDefault(row.value("tags_json", "[]"), Json::array());
    r["note"] = row.value("note", "");
    r["bodySize"] = row.value("body_size", 0);
    r["createdAt"] = row.value("created_at", "");
    r["updatedAt"] = row.value("updated_at", "");
    if (includeBody) r["body"] = row.value("body_text", "");
    return r;
}

Json RequestStore::rowToResponse(const Json& row) {
    Json r;
    r["id"] = row.value("id", "");
    r["requestId"] = row.value("request_id", "");
    r["traceId"] = row.value("trace_id", "");
    r["statusCode"] = row.value("status_code", 0);
    r["headers"] = parseJsonOrDefault(row.value("headers_json", "[]"), Json::array());
    r["body"] = row.value("body_text", "");
    r["bodySize"] = row.value("body_size", 0);
    r["usage"] = parseJsonOrDefault(row.value("usage_json", "{}"), Json::object());
    r["finishReason"] = row.value("finish_reason", "");
    r["model"] = row.value("model", "");
    r["providerId"] = row.value("provider_id", "");
    r["ttftMs"] = row.value("ttft_ms", 0);
    r["latencyMs"] = row.value("latency_ms", 0);
    r["stream"] = row.value("stream", 0) != 0;
    r["chunkCount"] = row.value("chunk_count", 0);
    r["error"] = row.value("error", "");
    r["injected"] = row.value("injected", 0) != 0;
    r["modified"] = row.value("modified", 0) != 0;
    r["createdAt"] = row.value("created_at", "");
    return r;
}

Json RequestStore::getRequest(const std::string& id, bool includeBody) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM requests WHERE id=?", {id});
    if (row.is_null()) return Json();
    return rowToRequest(row, includeBody);
}

Json RequestStore::getRequestByField(const std::string& field, const std::string& value) {
    static const std::set<std::string> allowed = {"id", "trace_id", "session_id", "task_id"};
    if (!allowed.count(field)) return Json();
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM requests WHERE " + field + "=?", {value});
    if (row.is_null()) return Json();
    return rowToRequest(row, true);
}

Json RequestStore::getResponseForRequest(const std::string& requestId) {
    auto row = DatabaseManager::instance().queryOne(
        "SELECT * FROM responses WHERE request_id=? ORDER BY created_at DESC LIMIT 1", {requestId});
    if (row.is_null()) return Json();
    return rowToResponse(row);
}

Json RequestStore::getResponse(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM responses WHERE id=?", {id});
    if (row.is_null()) return Json();
    return rowToResponse(row);
}

Json RequestStore::listResponses(int limit, int offset) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM responses ORDER BY created_at DESC LIMIT ? OFFSET ?", {limit, offset});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(rowToResponse(r));
    return out;
}

std::string RequestStore::buildFilterWhere(const Json& f, std::vector<Json>& params) {
    std::vector<std::string> clauses;
    auto addEq = [&](const char* col, const char* key) {
        if (f.contains(key) && !f[key].is_null()) {
            if (f[key].is_string() && f[key].get<std::string>().empty()) return;
            clauses.push_back(std::string(col) + " = ?");
            params.push_back(f[key]);
        }
    };
    addEq("project_id", "projectId");
    addEq("model", "model");
    addEq("provider_id", "providerId");
    addEq("status", "status");
    addEq("state", "state");
    addEq("agent_source", "agentSource");
    addEq("trace_id", "traceId");
    addEq("session_id", "sessionId");
    addEq("protocol", "protocol");
    if (f.contains("stream") && !f["stream"].is_null())
        { clauses.push_back("stream = ?"); params.push_back(f["stream"].get<bool>() ? 1 : 0); }
    if (f.contains("intercepted") && !f["intercepted"].is_null())
        { clauses.push_back("intercepted = ?"); params.push_back(f["intercepted"].get<bool>() ? 1 : 0); }
    if (f.contains("modified") && !f["modified"].is_null())
        { clauses.push_back("modified = ?"); params.push_back(f["modified"].get<bool>() ? 1 : 0); }
    if (f.contains("mocked") && !f["mocked"].is_null())
        { clauses.push_back("mocked = ?"); params.push_back(f["mocked"].get<bool>() ? 1 : 0); }
    if (f.contains("replayed") && !f["replayed"].is_null())
        { clauses.push_back("replayed = ?"); params.push_back(f["replayed"].get<bool>() ? 1 : 0); }
    if (f.contains("from") && f["from"].is_string())
        { clauses.push_back("created_at >= ?"); params.push_back(f["from"]); }
    if (f.contains("to") && f["to"].is_string())
        { clauses.push_back("created_at <= ?"); params.push_back(f["to"]); }
    if (f.contains("failed") && f["failed"].get<bool>())
        { clauses.push_back("status IN ('FAILED','TIMEOUT','REJECTED','BLOCKED','STREAM_INTERRUPTED')"); }
    if (f.contains("query") && f["query"].is_string() && !f["query"].get<std::string>().empty()) {
        std::string q = "%" + f["query"].get<std::string>() + "%";
        clauses.push_back("(id LIKE ? OR body_text LIKE ? OR path LIKE ? OR model LIKE ? OR trace_id LIKE ?)");
        params.push_back(q); params.push_back(q); params.push_back(q); params.push_back(q); params.push_back(q);
    }
    if (clauses.empty()) return "";
    return " WHERE " + join(clauses, " AND ");
}

Json RequestStore::listRequests(const Json& filters) {
    std::vector<Json> params;
    std::string where = buildFilterWhere(filters, params);
    int limit = filters.value("limit", 50);
    int offset = filters.value("offset", 0);
    if (limit > 500) limit = 500;
    std::string sql = "SELECT * FROM requests" + where + " ORDER BY created_at DESC LIMIT ? OFFSET ?";
    params.push_back(limit);
    params.push_back(offset);
    auto rows = DatabaseManager::instance().query(sql, params);
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(rowToRequest(r, false));
    return out;
}

int RequestStore::countRequests(const Json& filters) {
    std::vector<Json> params;
    std::string where = buildFilterWhere(filters, params);
    auto row = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM requests" + where, params);
    return row.value("c", 0);
}

Json RequestStore::searchRequests(const Json& filters, int& total) {
    std::string q = filters.value("q", filters.value("query", ""));
    std::string mode = filters.value("mode", "text");
    int limit = filters.value("limit", 50);
    int offset = filters.value("offset", 0);
    if (limit < 1 || limit > 500) limit = 50;
    if (offset < 0) offset = 0;
    auto& db = DatabaseManager::instance();

    std::vector<std::string> clauses;
    std::vector<Json> params;
    auto addEq = [&](const char* apiKey, const char* col) {
        if (filters.contains(apiKey) && filters[apiKey].is_string() &&
            !filters[apiKey].get<std::string>().empty()) {
            clauses.push_back(std::string("r.") + col + " = ?");
            params.push_back(filters[apiKey]);
        }
    };
    addEq("projectId", "project_id");
    addEq("model", "model");
    addEq("providerId", "provider_id");
    addEq("sessionId", "session_id");
    addEq("state", "state");
    if (filters.contains("from") && filters["from"].is_string()) {
        clauses.push_back("r.created_at >= ?"); params.push_back(filters["from"]);
    }
    if (filters.contains("to") && filters["to"].is_string()) {
        clauses.push_back("r.created_at <= ?"); params.push_back(filters["to"]);
    }

    bool fts = false;
    if (mode != "regex") {
        auto probe = db.queryOne("SELECT 1 AS ok FROM request_fts LIMIT 1");
        fts = !probe.is_null();
    }

    std::string queryWhere;
    std::vector<Json> countParams = params;
    if (mode == "regex") {
        std::string like = "%" + q + "%";
        queryWhere = "r.body_text LIKE ? OR r.path LIKE ? OR r.model LIKE ?";
        params.insert(params.begin(), {like, like, like});
        countParams.insert(countParams.begin(), {like, like, like});
    } else if (fts && !q.empty()) {
        std::vector<std::string> tokens;
        std::string cur;
        for (char c : q) {
            if (std::isalnum((unsigned char)c) || (unsigned char)c >= 0x80) cur.push_back(c);
            else if (!cur.empty()) { tokens.push_back(cur); cur.clear(); }
        }
        if (!cur.empty()) tokens.push_back(cur);
        std::string expr;
        for (const auto& t : tokens) {
            if (!expr.empty()) expr += " OR ";
            expr += "\"" + t + "\"";
        }
        if (expr.empty()) expr = "NEVER_MATCH";
        queryWhere = "r.rowid IN (SELECT rowid FROM request_fts WHERE request_fts MATCH ?)";
        params.insert(params.begin(), expr);
        countParams.insert(countParams.begin(), expr);
    } else {
        std::string like = "%" + q + "%";
        queryWhere = "(r.body_text LIKE ? OR r.path LIKE ? OR r.model LIKE ? OR r.trace_id LIKE ?)";
        params.insert(params.begin(), {like, like, like, like});
        countParams.insert(countParams.begin(), {like, like, like, like});
    }

    std::string where = queryWhere;
    for (const auto& c : clauses) where += " AND " + c;
    std::string sql = "SELECT r.* FROM requests r WHERE " + where +
                      " ORDER BY r.created_at DESC LIMIT ? OFFSET ?";

    total = db.queryOne("SELECT COUNT(*) AS c FROM requests r WHERE " + where, countParams).value("c", 0);
    std::vector<Json> qp = params;
    qp.push_back(limit);
    qp.push_back(offset);
    auto rows = db.query(sql, qp);
    Json out = Json::array();
    for (const auto& row : rows) {
        Json item = rowToRequest(row, false);
        item["snippet"] = row.value("body_text", "").substr(0, 300);
        out.push_back(item);
    }
    return out;
}

bool RequestStore::deleteRequest(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM requests WHERE id=?", {id}) == 0;
}

int RequestStore::deleteRequestsOlderThan(const std::string& isoDate) {
    auto row = DatabaseManager::instance().queryOne(
        "SELECT COUNT(*) AS c FROM requests WHERE created_at < ?", {isoDate});
    int c = row.value("c", 0);
    DatabaseManager::instance().execute("DELETE FROM requests WHERE created_at < ?", {isoDate});
    return c;
}

int RequestStore::purgeAll() {
    auto row = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM requests");
    int c = row.value("c", 0);
    DatabaseManager::instance().execute("DELETE FROM requests");
    DatabaseManager::instance().execute("DELETE FROM responses");
    DatabaseManager::instance().execute("DELETE FROM api_usage");
    return c;
}

Json RequestStore::listRequestVersions(const std::string& requestId) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM request_versions WHERE request_id=? ORDER BY version_no ASC", {requestId});
    Json out = Json::array();
    for (const auto& r : rows)
        out.push_back({{"id", r.value("id", "")}, {"versionNo", r.value("version_no", 0)},
                       {"body", r.value("body_text", "")}, {"note", r.value("note", "")},
                       {"createdAt", r.value("created_at", "")}});
    return out;
}

Json RequestStore::listResponseVersions(const std::string& responseId) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM response_versions WHERE response_id=? ORDER BY version_no ASC", {responseId});
    Json out = Json::array();
    for (const auto& r : rows)
        out.push_back({{"id", r.value("id", "")}, {"versionNo", r.value("version_no", 0)},
                       {"body", r.value("body_text", "")}, {"note", r.value("note", "")},
                       {"createdAt", r.value("created_at", "")}});
    return out;
}

void RequestStore::addResponseVersion(const std::string& responseId, const std::string& body,
                                      const std::string& note) {
    auto cnt = DatabaseManager::instance().queryOne(
        "SELECT COALESCE(MAX(version_no),0) AS m FROM response_versions WHERE response_id=?", {responseId});
    int v = cnt.value("m", 0) + 1;
    DatabaseManager::instance().execute(
        "INSERT INTO response_versions (id, response_id, version_no, body_text, note, created_at) VALUES (?,?,?,?,?,?)",
        {generateId("rver"), responseId, v, body, note, iso8601Now()});
}

void RequestStore::saveToolDefinitions(const std::string& projectId, const std::string& requestId,
                                       const std::vector<ToolDefinition>& tools) {
    for (const auto& t : tools) {
        auto existing = DatabaseManager::instance().queryOne(
            "SELECT id FROM tool_definitions WHERE name=? AND request_id=?", {t.name, requestId});
        if (!existing.is_null()) continue;
        DatabaseManager::instance().execute(
            "INSERT INTO tool_definitions (id, project_id, request_id, name, description, schema_json, version, created_at) "
            "VALUES (?,?,?,?,?,?,?,?)",
            {generateId("tooldef"), projectId, requestId, t.name, t.description, t.schema.dump(), 1, iso8601Now()});
    }
}

void RequestStore::saveToolCalls(const std::string& requestId, const std::string& responseId,
                                 const std::string& traceId, const std::string& model,
                                 const std::vector<ToolCallInfo>& calls) {
    for (const auto& c : calls) {
        DatabaseManager::instance().execute(
            "INSERT INTO tool_calls (id, request_id, response_id, trace_id, tool_call_id, name, arguments_text, model, created_at) "
            "VALUES (?,?,?,?,?,?,?,?,?)",
            {generateId("toolcall"), requestId, responseId, traceId, c.id, c.name, c.arguments, model, iso8601Now()});
    }
}

void RequestStore::saveToolResults(const std::string& requestId,
                                   const std::vector<MessageInfo>& messages) {
    for (const auto& m : messages) {
        if (m.toolCallId.empty()) continue;
        // Only store a result once per tool call, even if replay/restore re-runs parsing.
        auto existing = DatabaseManager::instance().queryOne(
            "SELECT id FROM tool_call_results WHERE request_id=? AND tool_call_id=?",
            {requestId, m.toolCallId});
        if (!existing.is_null()) continue;
        Json parsed;
        std::string text = m.content;
        if (tryParseJson(text, parsed)) text = SensitiveFilter::instance().applyRules(
            SensitiveFilter::instance().maskJson(parsed), "storage").dump();
        else text = SensitiveFilter::instance().applyRulesToText(
            SensitiveFilter::instance().maskText(text), "storage");
        DatabaseManager::instance().execute(
            "INSERT INTO tool_call_results (id, request_id, tool_call_id, result_text, is_error, created_at) "
            "VALUES (?,?,?,?,?,?)",
            {generateId("toolres"), requestId, m.toolCallId, text, 0, iso8601Now()});
    }
}

void RequestStore::addTagToRequest(const std::string& requestId, const std::string& tag) {
    auto row = DatabaseManager::instance().queryOne("SELECT tags_json FROM requests WHERE id=?", {requestId});
    Json tags = parseJsonOrDefault(row.value("tags_json", "[]"), Json::array());
    bool found = false;
    for (const auto& t : tags) if (t.is_string() && t.get<std::string>() == tag) found = true;
    if (!found) tags.push_back(tag);
    DatabaseManager::instance().execute("UPDATE requests SET tags_json=? WHERE id=?", {tags.dump(), requestId});
}

Json RequestStore::listTags() {
    auto rows = DatabaseManager::instance().query("SELECT tags_json FROM requests");
    std::set<std::string> uniq;
    for (const auto& r : rows) {
        Json tags = parseJsonOrDefault(r.value("tags_json", "[]"), Json::array());
        for (const auto& t : tags) if (t.is_string()) uniq.insert(t.get<std::string>());
    }
    Json out = Json::array();
    for (const auto& t : uniq) out.push_back(t);
    return out;
}

} // namespace agentlens
