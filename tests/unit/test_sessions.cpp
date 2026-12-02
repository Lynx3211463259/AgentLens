#include <catch.hpp>
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/SessionGrouper.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("Sessions are captured, listed and regrouped", "[sessions]") {
    std::string path = (fs::temp_directory_path() / ("al_sess_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));
    REQUIRE(Migrations::currentVersion() >= 11);

    std::string now = iso8601Now();
    std::string id = generateId("req");
    DatabaseManager::instance().execute(
        "INSERT INTO requests (id,project_id,trace_id,session_id,task_id,agent_source,method,path,status,state,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, "p1", "0123456789abcdef0123456789abcdef", "s1", "t1", "demo-agent",
         "POST", "/v1/chat/completions", "COMPLETED", "COMPLETED", now, now});

    RequestContext ctx;
    ctx.id = id;
    ctx.projectId = "p1";
    ctx.traceId = "0123456789abcdef0123456789abcdef";
    ctx.sessionId = "s1";
    ctx.taskId = "t1";
    ctx.agentSource = "demo-agent";
    ctx.path = "/v1/chat/completions";
    SessionGrouper::instance().ensureRequestContext(ctx);

    auto detail = SessionGrouper::instance().getSession("s1");
    REQUIRE_FALSE(detail.is_null());
    REQUIRE(detail["requestCount"] == 1);
    REQUIRE(detail["tasks"].size() == 1);
    REQUIRE(SessionGrouper::instance().listSessions(Json::object()).size() == 1);
    REQUIRE(SessionGrouper::instance().timeline("s1", 100, 0).size() >= 1);
    REQUIRE(SessionGrouper::instance().countSessions(Json::object()) == 1);

    std::string ruleId = SessionGrouper::instance().upsertRule(
        Json{{"kind", "field"}, {"config", {{"field", "path"}, {"value", "chat"}}}});
    REQUIRE_FALSE(ruleId.empty());
    REQUIRE(SessionGrouper::instance().listRules().size() == 1);
    REQUIRE(SessionGrouper::instance().regroup("p1") >= 1);
    auto row = DatabaseManager::instance().queryOne("SELECT session_id FROM requests WHERE id=?", {id});
    REQUIRE(row.value("session_id", "") == "/v1/chat/completions");

    SessionGrouper::instance().closeSession("/v1/chat/completions");
    auto closed = SessionGrouper::instance().getSession("/v1/chat/completions");
    REQUIRE(closed.value("status", "") == "closed");

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}
