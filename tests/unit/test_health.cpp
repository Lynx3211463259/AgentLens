#include <catch.hpp>
#include "agentlens/core/ConfigManager.h"
#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("HealthMonitor records failures, cooldown and recovery", "[health]") {
    std::string path = (fs::temp_directory_path() / ("al_health_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));
    ConfigManager::instance().set("health.failureThreshold", 2);
    ConfigManager::instance().set("health.cooldownSeconds", 60);
    ConfigManager::instance().set("health.failoverEnabled", true);

    std::string primary = generateId("prov");
    std::string backup = generateId("prov");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO providers (id,name,protocol,base_url,failover_group,priority,enabled,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        {primary, "Primary", "openai_chat", "http://127.0.0.1:1/v1", "pool", 10, 1, now, now});
    DatabaseManager::instance().execute(
        "INSERT INTO providers (id,name,protocol,base_url,failover_group,priority,enabled,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        {backup, "Backup", "openai_chat", "http://127.0.0.1:2/v1", "pool", 20, 1, now, now});
    std::string modelId = generateId("model");
    DatabaseManager::instance().execute(
        "INSERT INTO models (id,provider_id,model_id,name,protocol,enabled,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?)",
        {modelId, primary, "shared-model", "Shared", "openai_chat", 1, now, now});
    DatabaseManager::instance().execute(
        "INSERT INTO models (id,provider_id,model_id,name,protocol,enabled,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?)",
        {generateId("model"), backup, "shared-model", "Shared Backup", "openai_chat", 1, now, now});

    auto candidates = ProviderManager::instance().resolveCandidates("shared-model", "");
    REQUIRE(candidates.size() == 2);
    REQUIRE(candidates[0].first.id == primary);

    HealthMonitor::instance().recordFailure(primary, "timeout");
    REQUIRE(HealthMonitor::instance().isAvailable(primary));
    HealthMonitor::instance().recordFailure(primary, "timeout again");
    REQUIRE_FALSE(HealthMonitor::instance().isAvailable(primary));
    auto health = DatabaseManager::instance().queryOne(
        "SELECT * FROM provider_health WHERE provider_id=?", {primary});
    REQUIRE(health.value("status", "") == "unhealthy");
    REQUIRE_FALSE(health.value("cooldown_until", "").empty());
    auto alerts = DatabaseManager::instance().query(
        "SELECT * FROM notifications WHERE category='health' AND related_id=?", {primary});
    REQUIRE(alerts.size() == 1);

    HealthMonitor::instance().recordSuccess(primary);
    REQUIRE(HealthMonitor::instance().isAvailable(primary));
    health = DatabaseManager::instance().queryOne(
        "SELECT * FROM provider_health WHERE provider_id=?", {primary});
    REQUIRE(health.value("status", "") == "healthy");
    REQUIRE(health.value("consecutive_failures", 0) == 0);

    DatabaseManager::instance().close();
    fs::remove(path);
}
