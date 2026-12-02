#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/testing/ScheduleRunner.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("ScheduleRunner computes cron and one-shot next runs", "[schedule]") {
    Json cron = {{"cron_expr", "*/15 * * * *"}, {"start_at", ""}, {"stop_at", ""}};
    std::string next = ScheduleRunner::computeNextRun(cron, parseIso8601("2026-01-01T00:07:00.000Z"));
    REQUIRE(next == "2026-01-01T00:15:00.000Z");

    Json daily = {{"cron_expr", "0 3 * * *"}, {"start_at", ""}, {"stop_at", ""}};
    REQUIRE(ScheduleRunner::computeNextRun(daily, parseIso8601("2026-01-01T03:01:00.000Z")) ==
            "2026-01-02T03:00:00.000Z");

    Json once = {{"cron_expr", ""}, {"start_at", "2026-01-01T04:00:00.000Z"}, {"stop_at", ""}};
    REQUIRE(ScheduleRunner::computeNextRun(once, parseIso8601("2026-01-01T03:00:00.000Z")) ==
            "2026-01-01T04:00:00.000Z");
    REQUIRE(ScheduleRunner::computeNextRun(once, parseIso8601("2026-01-01T05:00:00.000Z")).empty());
}

TEST_CASE("ScheduleRunner persists schedule runs and due execution", "[schedule]") {
    std::string path = (fs::temp_directory_path() / ("al_sched_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = generateId("sched");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO schedules (id,kind,name,config_json,cron_expr,start_at,stop_at,enabled,"
        "overlap_policy,last_run_at,next_run_at,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, "replay", "Due job", "{\"limit\":0}", "*/5 * * * *", "", "", 1, "skip", "",
         iso8601(nowMillis() - 60000), now, now});

    ScheduleRunner::instance().runDue(nowMillis());
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {id});
    REQUIRE_FALSE(row.value("next_run_at", "").empty());
    REQUIRE_FALSE(row.value("last_run_at", "").empty());

    DatabaseManager::instance().execute(
        "INSERT INTO schedule_runs (id,schedule_id,status,job_id,error,started_at,ended_at,result_json) "
        "VALUES (?,?,?,?,?,?,?,?)",
        {generateId("schedrun"), id, "running", "", "", now, "", "{}"});
    auto before = DatabaseManager::instance().queryOne("SELECT next_run_at FROM schedules WHERE id=?", {id});
    ScheduleRunner::instance().runDue(nowMillis());
    auto after = DatabaseManager::instance().queryOne("SELECT next_run_at FROM schedules WHERE id=?", {id});
    REQUIRE(before.value("next_run_at", "") == after.value("next_run_at", ""));
    DatabaseManager::instance().execute("DELETE FROM schedule_runs WHERE schedule_id=?", {id});

    Json result = ScheduleRunner::instance().executeNow(id);
    REQUIRE(result.value("ok", false));
    REQUIRE_FALSE(result.value("runId", "").empty());
    auto runs = ScheduleRunner::instance().listRuns(id, 10);
    REQUIRE(runs.size() == 1);
    REQUIRE(runs[0].value("status", "") == "completed");

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}
