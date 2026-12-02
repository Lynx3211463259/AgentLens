#include "agentlens/storage/SessionGrouper.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <algorithm>

namespace agentlens {

namespace {

Json parseObj(const std::string& text) {
    return parseJsonOrDefault(text, Json::object());
}

std::string headerOr(const std::string& name, const std::string& def) {
    return name.empty() ? def : name;
}

std::vector<Json> enabledRules() {
    return DatabaseManager::instance().query(
        "SELECT * FROM session_rules WHERE enabled=1 ORDER BY priority ASC, created_at ASC");
}

bool matchesValue(const std::string& kind, const Json& cfg, const std::string& value) {
    std::string v = toLower(value);
    if (kind == "sessionId") {
        std::string pattern = toLower(cfg.value("value", ""));
        if (pattern.empty()) return !value.empty();
        return v.find(pattern) != std::string::npos;
    }
    if (kind == "agent") {
        std::string pattern = toLower(cfg.value("value", ""));
        return !pattern.empty() && v.find(pattern) != std::string::npos;
    }
    if (kind == "time_window") return cfg.value("enabled", true);
    if (kind == "field") {
        std::string pattern = toLower(cfg.value("value", ""));
        return !pattern.empty() && v.find(pattern) != std::string::npos;
    }
    return false;
}

std::string ruleSessionId(const RequestContext& ctx) {
    for (const auto& r : enabledRules()) {
        std::string kind = r.value("kind", "");
        if (kind == "sessionId") {
            Json cfg = parseObj(r.value("config_json", "{}"));
            if (matchesValue(kind, cfg, ctx.sessionId)) return ctx.sessionId;
        } else if (kind == "agent") {
            Json cfg = parseObj(r.value("config_json", "{}"));
            std::string agent = ctx.agentSource;
            if (cfg.contains("header")) {
                for (const auto& kv : ctx.headers) {
                    if (toLower(kv.first) == toLower(cfg.value("header", ""))) {
                        agent = kv.second;
                        break;
                    }
                }
            }
            if (matchesValue(kind, cfg, agent)) return agent.empty() ? ctx.sessionId : agent;
        } else if (kind == "field") {
            Json cfg = parseObj(r.value("config_json", "{}"));
            std::string field = cfg.value("field", "path");
            std::string value;
            if (field == "path") value = ctx.path;
            else if (field == "model") value = ctx.model;
            else if (field == "providerId") value = ctx.providerId;
            else if (field == "taskId") value = ctx.taskId;
            else if (field == "agentSource") value = ctx.agentSource;
            else if (field == "traceId") value = ctx.traceId;
            if (matchesValue(kind, cfg, value)) return value.empty() ? ctx.sessionId : value;
        }
    }
    return ctx.sessionId;
}

std::string sourceIdFor(const RequestContext& ctx) {
    std::string ua = ctx.agentSource.empty() ? "unknown" : ctx.agentSource;
    auto row = DatabaseManager::instance().queryOne(
        "SELECT id FROM agent_sources WHERE project_id=? AND user_agent=? ORDER BY first_seen_at ASC LIMIT 1",
        {ctx.projectId, ua});
    if (!row.is_null()) return row.value("id", "");
    std::string id = generateId("src");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO agent_sources (id,project_id,name,user_agent,first_seen_at,last_seen_at,request_count) "
        "VALUES (?,?,?,?,?,?,0)",
        {id, ctx.projectId, ua, ua, now, now});
    return id;
}

} // namespace

SessionGrouper& SessionGrouper::instance() {
    static SessionGrouper inst;
    return inst;
}

void SessionGrouper::ensureRequestContext(RequestContext& ctx) {
    if (!ConfigManager::instance().getBool("sessions.enabled", true)) return;
    if (!ConfigManager::instance().getBool("sessions.autoCreate", true) && ctx.sessionId.empty()) return;
    if (!DatabaseManager::instance().isOpen()) return;
    std::string now = iso8601Now();
    std::string sessionId = headerOr(ruleSessionId(ctx), "session-" + ctx.traceId);
    ctx.sessionId = sessionId;
    std::string ua = ctx.agentSource.empty() ? "unknown" : ctx.agentSource;
    std::string sourceId = sourceIdFor(ctx);
    DatabaseManager::instance().execute(
        "INSERT INTO agent_sources (id,project_id,name,user_agent,first_seen_at,last_seen_at,request_count) "
        "VALUES (?,?,?,?,?,?,1) ON CONFLICT(id) DO UPDATE SET last_seen_at=excluded.last_seen_at, "
        "request_count=request_count+1",
        {sourceId, ctx.projectId, ua, ua, now, now});
    auto srow = DatabaseManager::instance().queryOne(
        "SELECT id FROM agent_sessions WHERE id=?", {sessionId});
    if (srow.is_null()) {
        DatabaseManager::instance().execute(
            "INSERT INTO agent_sessions (id,project_id,agent_source_id,title,started_at,metadata_json) "
            "VALUES (?,?,?,?,?,?)",
            {sessionId, ctx.projectId, sourceId, sessionId, now,
             Json{{"header", ConfigManager::instance().getString("sessions.header", "X-Session-Id")}}.dump()});
    } else {
        DatabaseManager::instance().execute(
            "UPDATE agent_sessions SET agent_source_id=?, ended_at=? WHERE id=?",
            {sourceId, "", sessionId});
    }
    DatabaseManager::instance().execute(
        "UPDATE requests SET session_id=? WHERE id=?", {sessionId, ctx.id});
    if (!ctx.taskId.empty()) {
        auto trow = DatabaseManager::instance().queryOne(
            "SELECT id FROM agent_tasks WHERE id=?", {ctx.taskId});
        if (trow.is_null()) {
            DatabaseManager::instance().execute(
                "INSERT INTO agent_tasks (id,project_id,session_id,trace_id,title,status,started_at) "
                "VALUES (?,?,?,?,?,?,?)",
                {ctx.taskId, ctx.projectId, sessionId, ctx.traceId, ctx.taskId, "running", now});
        } else {
            DatabaseManager::instance().execute(
                "UPDATE agent_tasks SET session_id=?, trace_id=? WHERE id=?",
                {sessionId, ctx.traceId, ctx.taskId});
        }
    }
}

int SessionGrouper::regroup(const std::string& projectId) {
    if (!DatabaseManager::instance().isOpen()) return 0;
    int changed = 0;
    std::string now = iso8601Now();
    std::string sql = "SELECT * FROM requests";
    std::vector<Json> params;
    if (!projectId.empty()) { sql += " WHERE project_id=?"; params.push_back(projectId); }
    for (const auto& row : DatabaseManager::instance().query(sql, params)) {
        RequestContext ctx;
        ctx.id = row.value("id", "");
        ctx.projectId = row.value("project_id", "");
        ctx.traceId = row.value("trace_id", "");
        ctx.sessionId = row.value("session_id", "");
        ctx.taskId = row.value("task_id", "");
        ctx.agentSource = row.value("agent_source", "");
        ctx.path = row.value("path", "");
        ctx.providerId = row.value("provider_id", "");
        ctx.model = row.value("model", "");
        ctx.headers = Json::array();
        std::string target = headerOr(ruleSessionId(ctx), ctx.sessionId.empty() ? "session-" + ctx.traceId : ctx.sessionId);
        auto sessionRow = DatabaseManager::instance().queryOne("SELECT id FROM agent_sessions WHERE id=?", {target});
        if (sessionRow.is_null()) {
            DatabaseManager::instance().execute(
                "INSERT INTO agent_sessions (id,project_id,agent_source_id,title,started_at,metadata_json) "
                "VALUES (?,?,?,?,?,?)",
                {target, ctx.projectId, sourceIdFor(ctx), target, now,
                 Json{{"regrouped", true}}.dump()});
        }
        if (target != row.value("session_id", "")) {
            DatabaseManager::instance().execute("UPDATE requests SET session_id=? WHERE id=?", {target, ctx.id});
            ++changed;
        }
        if (!ctx.taskId.empty()) {
            DatabaseManager::instance().execute("UPDATE agent_tasks SET session_id=? WHERE id=?", {target, ctx.taskId});
        }
    }
    return changed;
}

Json SessionGrouper::listSessions(const Json& filters) const {
    if (!DatabaseManager::instance().isOpen()) return Json::array();
    std::vector<std::string> wheres;
    std::vector<Json> params;
    for (const char* p : {"projectId", "agentSource", "status", "from", "to"}) {
        if (filters.contains(p) && !filters[p].get<std::string>().empty()) {
            std::string key = std::string(p) == "projectId" ? "project_id" : std::string(p) == "agentSource" ? "user_agent" : std::string(p);
            if (key == "from") { wheres.push_back("s.started_at>=?"); }
            else if (key == "to") { wheres.push_back("s.started_at<=?"); }
            else if (key == "status") {
                std::string v = filters[p].get<std::string>();
                wheres.push_back(v == "closed" ? "s.ended_at IS NOT NULL AND s.ended_at<>''" : "(s.ended_at IS NULL OR s.ended_at='')");
            } else { wheres.push_back("s." + key + "=?"); }
            params.push_back(filters[p].get<std::string>());
        }
    }
    if (filters.contains("sessionId") && !filters["sessionId"].get<std::string>().empty()) {
        wheres.push_back("s.id=?");
        params.push_back(filters["sessionId"].get<std::string>());
    }
    std::string where = wheres.empty() ? "" : " WHERE " + join(wheres, " AND ");
    std::string sql =
        "SELECT s.*, src.user_agent, src.name AS source_name, "
        "(SELECT COUNT(*) FROM requests r WHERE r.session_id=s.id) AS request_count, "
        "(SELECT COUNT(*) FROM agent_tasks t WHERE t.session_id=s.id) AS task_count, "
        "CASE WHEN s.ended_at IS NOT NULL AND s.ended_at<>'' THEN 'closed' ELSE 'active' END AS status "
        "FROM agent_sessions s LEFT JOIN agent_sources src ON src.id=s.agent_source_id"
        + where + " ORDER BY s.started_at DESC LIMIT ? OFFSET ?";
    params.push_back(filters.value("limit", 50));
    params.push_back(filters.value("offset", 0));
    Json out = Json::array();
    for (const auto& row : DatabaseManager::instance().query(sql, params)) {
        out.push_back(Json{{"id", row.value("id", "")},
                           {"projectId", row.value("project_id", "")},
                           {"agentSourceId", row.value("agent_source_id", "")},
                           {"agentSource", row.value("user_agent", "")},
                           {"title", row.value("title", "")},
                           {"startedAt", row.value("started_at", "")},
                           {"endedAt", row.value("ended_at", "")},
                           {"metadata", parseObj(row.value("metadata_json", "{}"))},
                           {"requestCount", row.value("request_count", 0)},
                           {"taskCount", row.value("task_count", 0)},
                           {"status", row.value("status", "active")}});
    }
    return out;
}

int SessionGrouper::countSessions(const Json& filters) const {
    if (!DatabaseManager::instance().isOpen()) return 0;
    std::vector<std::string> wheres;
    std::vector<Json> params;
    if (filters.contains("projectId") && !filters["projectId"].get<std::string>().empty()) {
        wheres.push_back("project_id=?"); params.push_back(filters["projectId"].get<std::string>());
    }
    if (filters.contains("status") && filters["status"].get<std::string>() == "closed") {
        wheres.push_back("ended_at IS NOT NULL AND ended_at<>''");
    }
    std::string where = wheres.empty() ? "" : " WHERE " + join(wheres, " AND ");
    auto row = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM agent_sessions" + where, params);
    return row.value("c", 0);
}

Json SessionGrouper::getSession(const std::string& id) const {
    if (!DatabaseManager::instance().isOpen()) return Json();
    auto rows = listSessions(Json{{"sessionId", id}, {"limit", 1}, {"offset", 0}});
    if (rows.empty() || rows[0].value("id", "") != id) return Json();
    Json out = rows[0];
    out["tasks"] = Json::array();
    for (const auto& t : DatabaseManager::instance().query(
             "SELECT id,title,status,trace_id,started_at,ended_at,metadata_json FROM agent_tasks WHERE session_id=? ORDER BY started_at",
             {id})) {
        out["tasks"].push_back(Json{{"id", t.value("id", "")}, {"title", t.value("title", "")},
                                    {"status", t.value("status", "")}, {"traceId", t.value("trace_id", "")},
                                    {"startedAt", t.value("started_at", "")}, {"endedAt", t.value("ended_at", "")},
                                    {"metadata", parseObj(t.value("metadata_json", "{}"))}});
    }
    auto agg = DatabaseManager::instance().queryOne(
        "SELECT COUNT(*) AS requests, COALESCE(SUM(body_size),0) AS bytes FROM requests WHERE session_id=?", {id});
    out["stats"] = Json{{"requests", agg.value("requests", 0)}, {"bytes", agg.value("bytes", 0)}};
    return out;
}

Json SessionGrouper::timeline(const std::string& id, int limit, int offset) const {
    Json out = Json::array();
    if (!DatabaseManager::instance().isOpen()) return out;
    std::string sql =
        "SELECT 'request' AS kind, id, created_at AS at, method || ' ' || path AS title, state AS status, '' AS detail "
        "FROM requests WHERE session_id=? "
        "UNION ALL "
        "SELECT 'tool' AS kind, id, created_at AS at, name AS title, tool_call_id AS status, arguments_text AS detail "
        "FROM tool_calls WHERE request_id IN (SELECT id FROM requests WHERE session_id=?) "
        "ORDER BY at DESC LIMIT ? OFFSET ?";
    for (const auto& row : DatabaseManager::instance().query(sql, {id, id, limit, offset})) {
        out.push_back(Json{{"kind", row.value("kind", "")}, {"id", row.value("id", "")},
                           {"at", row.value("at", "")}, {"title", row.value("title", "")},
                           {"status", row.value("status", "")}, {"detail", row.value("detail", "")}});
    }
    return out;
}

Json SessionGrouper::aggregate() const {
    Json out = Json::object();
    if (!DatabaseManager::instance().isOpen()) return out;
    for (const auto& row : DatabaseManager::instance().query(
             "SELECT date(started_at) AS day, COUNT(*) AS sessions FROM agent_sessions GROUP BY day ORDER BY day DESC LIMIT 30")) {
        out[row.value("day", "")] = row.value("sessions", 0);
    }
    return out;
}

void SessionGrouper::closeSession(const std::string& id) {
    DatabaseManager::instance().execute(
        "UPDATE agent_sessions SET ended_at=? WHERE id=?", {iso8601Now(), id});
    DatabaseManager::instance().execute(
        "UPDATE agent_tasks SET status='completed', ended_at=? WHERE session_id=? AND (ended_at IS NULL OR ended_at='')",
        {iso8601Now(), id});
}

Json SessionGrouper::listSources() const {
    Json out = Json::array();
    if (!DatabaseManager::instance().isOpen()) return out;
    for (const auto& row : DatabaseManager::instance().query(
             "SELECT * FROM agent_sources ORDER BY last_seen_at DESC LIMIT 200")) {
        out.push_back(Json{{"id", row.value("id", "")}, {"projectId", row.value("project_id", "")},
                           {"name", row.value("name", "")}, {"userAgent", row.value("user_agent", "")},
                           {"firstSeenAt", row.value("first_seen_at", "")},
                           {"lastSeenAt", row.value("last_seen_at", "")},
                           {"requestCount", row.value("request_count", 0)}});
    }
    return out;
}

Json SessionGrouper::listRules() const {
    Json out = Json::array();
    if (!DatabaseManager::instance().isOpen()) return out;
    for (const auto& r : DatabaseManager::instance().query(
             "SELECT * FROM session_rules ORDER BY priority ASC, created_at ASC")) {
        out.push_back(Json{{"id", r.value("id", "")}, {"kind", r.value("kind", "")},
                           {"config", parseObj(r.value("config_json", "{}"))},
                           {"priority", r.value("priority", 100)},
                           {"enabled", r.value("enabled", 1) != 0},
                           {"createdAt", r.value("created_at", "")},
                           {"updatedAt", r.value("updated_at", "")}});
    }
    return out;
}

std::string SessionGrouper::upsertRule(const Json& body) {
    std::string id = body.value("id", generateId("srule"));
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO session_rules (id,kind,config_json,priority,enabled,created_at,updated_at) VALUES (?,?,?,?,?,?,?)",
        {id, body.value("kind", "sessionId"),
         body.value("config", Json::object()).dump(), body.value("priority", 100),
         body.value("enabled", true) ? 1 : 0, now, now});
    return id;
}

std::string SessionGrouper::updateRule(const std::string& id, const Json& body) {
    auto ex = DatabaseManager::instance().queryOne("SELECT * FROM session_rules WHERE id=?", {id});
    if (ex.is_null()) return "";
    DatabaseManager::instance().execute(
        "UPDATE session_rules SET kind=?,config_json=?,priority=?,enabled=?,updated_at=? WHERE id=?",
        {body.value("kind", ex.value("kind", "sessionId")),
         body.contains("config") ? body["config"].dump() : ex.value("config_json", "{}"),
         body.value("priority", ex.value("priority", 100)),
         body.value("enabled", ex.value("enabled", 1) != 0) ? 1 : 0, iso8601Now(), id});
    return id;
}

bool SessionGrouper::deleteRule(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM session_rules WHERE id=?", {id}) >= 0;
}

} // namespace agentlens
