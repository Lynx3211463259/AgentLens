#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>
#include <cstdio>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
std::string tempPath(const std::string& tag) {
    fs::path p = fs::temp_directory_path() /
                 ("agentlens_mig_" + tag + "_" + generateId("db") + ".db");
    return p.string();
}
} // namespace

TEST_CASE("Fresh database migrates to target version", "[migrations]") {
    std::string path = tempPath("fresh");
    REQUIRE(DatabaseManager::instance().open(path, 2));
    REQUIRE(Migrations::currentVersion() == 0);
    std::string err;
    REQUIRE(Migrations::run(err));
    REQUIRE(Migrations::currentVersion() == Migrations::targetVersion());
    REQUIRE(Migrations::targetVersion() >= 2);

    // The v2 audit result column exists.
    auto cols = DatabaseManager::instance().query("PRAGMA table_info(audit_logs)");
    bool hasResult = false;
    for (const auto& c : cols) if (c.value("name", "") == "result") hasResult = true;
    REQUIRE(hasResult);

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("Upgrading a real v1 database to latest preserves data", "[migrations]") {
    std::string path = tempPath("v1upgrade");
    REQUIRE(DatabaseManager::instance().open(path, 2));

    // Upgrade only to v1 (simulates an existing install on the old schema).
    std::string err;
    REQUIRE(Migrations::runTo(1, err));
    REQUIRE(Migrations::currentVersion() == 1);

    // Seed a row that must survive the v1->v2 upgrade.
    std::string now = "2026-01-01T00:00:00Z";
    REQUIRE(DatabaseManager::instance().execute(
        "INSERT INTO projects (id, name, created_at, updated_at) VALUES (?,?,?,?)",
        {"proj_v1", "Legacy", now, now}) == 0);
    REQUIRE(DatabaseManager::instance().execute(
        "INSERT INTO audit_logs (id, actor, action, resource_type, resource_id, detail_json, created_at) "
        "VALUES (?,?,?,?,?,?,?)",
        {"audit_v1", "local", "provider.create", "provider", "p1", "{}", now}) == 0);

    // Now upgrade to the latest.
    REQUIRE(Migrations::runTo(Migrations::targetVersion(), err));
    REQUIRE(Migrations::currentVersion() == Migrations::targetVersion());

    auto proj = DatabaseManager::instance().queryOne("SELECT name FROM projects WHERE id=?", {"proj_v1"});
    REQUIRE(proj.value("name", "") == "Legacy");

    // Legacy audit row got the default result value.
    auto audit = DatabaseManager::instance().queryOne("SELECT result FROM audit_logs WHERE id=?", {"audit_v1"});
    REQUIRE_FALSE(audit.is_null());
    REQUIRE(audit.value("result", "") == "success");

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("runTo is idempotent at or below current version", "[migrations]") {
    std::string path = tempPath("idem");
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));
    int v = Migrations::currentVersion();
    REQUIRE(Migrations::run(err));        // no-op
    REQUIRE(Migrations::currentVersion() == v);
    REQUIRE(Migrations::runTo(1, err));   // asking for older is a no-op success
    REQUIRE(Migrations::currentVersion() == v);
    DatabaseManager::instance().close();
    fs::remove(path);
}
