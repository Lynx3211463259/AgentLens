#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
std::string tempPath(const std::string& tag) {
    return (fs::temp_directory_path() /
            ("agentlens_notify_" + tag + "_" + generateId("db") + ".db")).string();
}
} // namespace

TEST_CASE("NotificationManager persists notifications", "[notification]") {
    std::string path = tempPath("persist");
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = NotificationManager::instance().publish(
        "budget", "high", "Cost exceeded", "Budget for gpt-4o exceeded $10",
        "budget", "rule1");
    REQUIRE_FALSE(id.empty());

    auto row = DatabaseManager::instance().queryOne("SELECT * FROM notifications WHERE id=?", {id});
    REQUIRE_FALSE(row.is_null());
    REQUIRE(row.value("category", "") == "budget");
    REQUIRE(row.value("priority", "") == "high");
    REQUIRE(row.value("related_id", "") == "rule1");

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("NotificationManager dedupes within TTL window", "[notification]") {
    std::string path = tempPath("dedupe");
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id1 = NotificationManager::instance().publishDeduped(
        "k1", 60, "health", "normal", "Down", "provider down");
    std::string id2 = NotificationManager::instance().publishDeduped(
        "k1", 60, "health", "normal", "Down", "provider down");
    REQUIRE_FALSE(id1.empty());
    REQUIRE(id2.empty()); // suppressed by dedupe

    // A different key is not suppressed.
    std::string id3 = NotificationManager::instance().publishDeduped(
        "k2", 60, "health", "normal", "Down", "provider down");
    REQUIRE_FALSE(id3.empty());

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("AuditWriter stores masked detail and result", "[audit]") {
    std::string path = tempPath("audit");
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    Json detail{{"providerId", "p1"}, {"apiKey", "sk-secret-1234567890"}};
    AuditWriter::instance().write("local", AuditActions::ProviderCreate, "provider", "p1", detail);

    auto row = DatabaseManager::instance().queryOne(
        "SELECT * FROM audit_logs WHERE action=?", {AuditActions::ProviderCreate});
    REQUIRE_FALSE(row.is_null());
    REQUIRE(row.value("actor", "") == "local");
    REQUIRE(row.value("resource_type", "") == "provider");
    REQUIRE(row.value("result", "") == "success");
    // The secret value must not be present verbatim in stored detail.
    std::string stored = row.value("detail_json", "");
    REQUIRE(stored.find("sk-secret-1234567890") == std::string::npos);

    AuditWriter::instance().write("local", AuditActions::ProviderDelete, "provider", "p1",
                                  Json::object(), "failure");
    auto failures = DatabaseManager::instance().query(
        "SELECT * FROM audit_logs WHERE action=? AND result=?",
        {AuditActions::ProviderDelete, "failure"});
    REQUIRE(failures.size() == 1);
    REQUIRE(failures[0].value("resource_id", "") == "p1");

    DatabaseManager::instance().close();
    fs::remove(path);
}
