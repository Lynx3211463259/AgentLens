#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/analytics/BudgetEvaluator.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/TimeUtil.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("BudgetEvaluator fires a deduped notification for a breached rule", "[budget]") {
    std::string path = (fs::temp_directory_path() / ("al_budget_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));
    ConfigManager::instance().set("budget.enabled", true);

    std::string id = generateId("budget");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO budget_rules (id,name,scope,metric,threshold,period,enabled,cooldown_seconds,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?)",
        {id, "Cost guard", "global", "cost", 1.0, "1h", 1, 3600, now, now});
    DatabaseManager::instance().execute(
        "INSERT INTO api_usage (id,request_id,project_id,model,cost,created_at) VALUES (?,?,?,?,?,?)",
        {generateId("u"), "r1", "", "gpt-4o", 2.5, now});

    BudgetEvaluator::instance().evaluateNow();
    auto alerts = DatabaseManager::instance().query(
        "SELECT * FROM budget_alert_state WHERE rule_id=?", {id});
    REQUIRE(alerts.size() == 1);
    auto notes = DatabaseManager::instance().query(
        "SELECT * FROM notifications WHERE category=? AND related_id=?", {"budget", id});
    REQUIRE(notes.size() == 1);

    // A second evaluation within the cooldown must not fire again.
    BudgetEvaluator::instance().evaluateNow();
    notes = DatabaseManager::instance().query(
        "SELECT * FROM notifications WHERE category=? AND related_id=?", {"budget", id});
    REQUIRE(notes.size() == 1);

    DatabaseManager::instance().close();
    fs::remove(path);
}
