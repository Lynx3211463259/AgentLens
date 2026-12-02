#include "agentlens/api/ApiRouter.h"
#include <sqlite3.h>
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/testing/ScheduleRunner.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

static Json scheduleToJson(const Json& r) {
    Json out;
    out["id"] = r.value("id", "");
    out["kind"] = r.value("kind", "replay");
    out["name"] = r.value("name", "");
    out["config"] = parseJsonOrDefault(r.value("config_json", "{}"), Json::object());
    out["cronExpr"] = r.value("cron_expr", "");
    out["startAt"] = r.value("start_at", "");
    out["stopAt"] = r.value("stop_at", "");
    out["enabled"] = r.value("enabled", 1) != 0;
    out["overlapPolicy"] = r.value("overlap_policy", "skip");
    out["lastRunAt"] = r.value("last_run_at", "");
    out["nextRunAt"] = r.value("next_run_at", "");
    out["createdAt"] = r.value("created_at", "");
    out["updatedAt"] = r.value("updated_at", "");
    return out;
}

static bool validKind(const std::string& kind) {
    return kind == "replay" || kind == "stress";
}

void registerScheduleRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/schedules", [](const httplib::Request& req, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM schedules ORDER BY created_at DESC LIMIT ?", {queryInt(req, "limit", 50)});
        Json arr = Json::array();
        for (const auto& r : rows) arr.push_back(scheduleToJson(r));
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/schedules", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string kind = b.value("kind", "replay");
        if (!validKind(kind)) { jsonError(res, 400, "kind must be replay or stress", "validation_error"); return; }
        std::string cron = b.value("cronExpr", "");
        std::string startAt = b.value("startAt", "");
        if (cron.empty() && startAt.empty()) {
            jsonError(res, 400, "cronExpr or startAt is required", "validation_error"); return;
        }
        std::string id = b.value("id", generateId("sched"));
        std::string now = iso8601Now();
        Json probe = {{"cron_expr", cron}, {"start_at", startAt}, {"stop_at", b.value("stopAt", "")}};
        std::string next = ScheduleRunner::computeNextRun(
            probe, cron.empty() ? 0 : nowMillis());
        int rc = DatabaseManager::instance().execute(
            "INSERT INTO schedules (id,kind,name,config_json,cron_expr,timezone,start_at,stop_at,"
            "enabled,overlap_policy,last_run_at,next_run_at,created_at,updated_at) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            {id, kind, b.value("name", "Scheduled job"),
             b.value("config", Json::object()).dump(), cron, b.value("timezone", "UTC"),
             startAt, b.value("stopAt", ""), b.value("enabled", true) ? 1 : 0,
             b.value("overlapPolicy", "skip"), "", next, now, now});
        if (rc != 0) { jsonError(res, 500, "failed to create schedule", "database_error"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "schedule.create", "schedule", id, Json::object());
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {id});
        jsonOk(res, scheduleToJson(row), 201);
    });

    svr.Get("/api/v1/schedules/runs", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScheduleRunner::instance().listRuns("", queryInt(req, "limit", 50)));
    });

    svr.Get(R"(/api/v1/schedules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {req.matches[1]});
        if (row.is_null()) { jsonError(res, 404, "schedule not found", "not_found"); return; }
        jsonOk(res, scheduleToJson(row));
    });

    svr.Put(R"(/api/v1/schedules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        auto ex = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {req.matches[1]});
        if (ex.is_null()) { jsonError(res, 404, "schedule not found", "not_found"); return; }
        std::string cron = b.value("cronExpr", ex.value("cron_expr", ""));
        std::string startAt = b.value("startAt", ex.value("start_at", ""));
        if (cron.empty() && startAt.empty()) {
            jsonError(res, 400, "cronExpr or startAt is required", "validation_error"); return;
        }
        Json probe = {{"cron_expr", cron}, {"start_at", startAt}, {"stop_at", b.value("stopAt", ex.value("stop_at", ""))}};
        std::string next = ScheduleRunner::computeNextRun(
            probe, cron.empty() ? 0 : nowMillis());
        DatabaseManager::instance().execute(
            "UPDATE schedules SET kind=?,name=?,config_json=?,cron_expr=?,timezone=?,start_at=?,"
            "stop_at=?,enabled=?,overlap_policy=?,next_run_at=?,updated_at=? WHERE id=?",
            {b.value("kind", ex.value("kind", "replay")), b.value("name", ex.value("name", "")),
             b.value("config", parseJsonOrDefault(ex.value("config_json", "{}"), Json::object())).dump(),
             cron, b.value("timezone", ex.value("timezone", "UTC")), startAt,
             b.value("stopAt", ex.value("stop_at", "")), b.value("enabled", ex.value("enabled", 1) != 0) ? 1 : 0,
             b.value("overlapPolicy", ex.value("overlap_policy", "skip")), next,
             iso8601Now(), req.matches[1]});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "schedule.update", "schedule", req.matches[1], Json::object());
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {req.matches[1]});
        jsonOk(res, scheduleToJson(row));
    });

    svr.Delete(R"(/api/v1/schedules/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = DatabaseManager::instance().execute("DELETE FROM schedules WHERE id=?", {req.matches[1]}) == SQLITE_OK;
        DatabaseManager::instance().execute("DELETE FROM schedule_runs WHERE schedule_id=?", {req.matches[1]});
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            "schedule.delete", "schedule", req.matches[1], Json::object());
        jsonOk(res, Json{{"ok", ok}});
    });

    svr.Post(R"(/api/v1/schedules/([^/]+)/run)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScheduleRunner::instance().executeNow(req.matches[1]), 201);
    });

    svr.Get(R"(/api/v1/schedules/([^/]+)/runs)", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ScheduleRunner::instance().listRuns(req.matches[1], queryInt(req, "limit", 50)));
    });
}

} // namespace api
} // namespace agentlens
