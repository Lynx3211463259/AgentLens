#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>
#include <cstdio>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
std::string tempDbPath() {
    static int n = 0;
    fs::path p = fs::temp_directory_path() /
                 ("agentlens_test_" + generateId("db") + "_" + std::to_string(n++) + ".db");
    return p.string();
}
} // namespace

TEST_CASE("DatabaseManager opens, migrates, and runs CRUD", "[database]") {
    std::string path = tempDbPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));
    REQUIRE(Migrations::currentVersion() >= 1);

    // insert + query
    std::string now = "2026-01-01T00:00:00Z";
    int rc = DatabaseManager::instance().execute(
        "INSERT INTO projects (id, name, description, created_at, updated_at) VALUES (?,?,?,?,?)",
        {"proj_test1", "Test Project", "desc", now, now});
    REQUIRE(rc == 0);

    Json row = DatabaseManager::instance().queryOne("SELECT * FROM projects WHERE id=?", {"proj_test1"});
    REQUIRE_FALSE(row.is_null());
    REQUIRE(row.value("name", "") == "Test Project");

    // update
    DatabaseManager::instance().execute("UPDATE projects SET name=? WHERE id=?", {"Renamed", "proj_test1"});
    row = DatabaseManager::instance().queryOne("SELECT name FROM projects WHERE id=?", {"proj_test1"});
    REQUIRE(row.value("name", "") == "Renamed");

    // list
    auto all = DatabaseManager::instance().query("SELECT * FROM projects");
    REQUIRE(all.size() >= 1);

    // delete
    DatabaseManager::instance().execute("DELETE FROM projects WHERE id=?", {"proj_test1"});
    row = DatabaseManager::instance().queryOne("SELECT * FROM projects WHERE id=?", {"proj_test1"});
    REQUIRE(row.is_null());

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("RequestStore round-trips a request", "[database]") {
    std::string path = tempDbPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->model = "gpt-4o";
    ctx->projectId = "p1";
    ctx->originalBody = "{\"model\":\"gpt-4o\",\"messages\":[]}";
    ctx->currentBody = ctx->originalBody;
    ctx->agentSource = "test-agent";
    RequestStore::instance().saveRequest(*ctx);

    Json fetched = RequestStore::instance().getRequest(ctx->id, true);
    REQUIRE_FALSE(fetched.is_null());
    REQUIRE(fetched.value("model", "") == "gpt-4o");
    REQUIRE(fetched.value("path", "") == "/v1/chat/completions");

    // version 1 recorded
    Json versions = RequestStore::instance().listRequestVersions(ctx->id);
    REQUIRE(versions.size() >= 1);

    // update state with latency
    RequestStore::instance().updateRequestState(ctx->id, "COMPLETED", "200", "", 123);
    Json after = RequestStore::instance().getRequest(ctx->id, false);
    REQUIRE(after.value("state", "") == "COMPLETED");
    REQUIRE(after.value("latencyMs", 0) == 123);

    // upsert keeps versions
    ctx->currentBody = "{\"model\":\"gpt-4o\",\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}";
    ctx->modified = true;
    RequestStore::instance().saveRequest(*ctx);
    Json v2 = RequestStore::instance().listRequestVersions(ctx->id);
    REQUIRE(v2.size() >= 1); // original version not lost

    int deleted = RequestStore::instance().purgeAll();
    REQUIRE(deleted >= 1);

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("Full-text search finds stored request bodies", "[database][search]") {
    std::string path = tempDbPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->model = "gpt-4o";
    ctx->originalBody = "{\"messages\":[{\"role\":\"user\",\"content\":\"semantic needle\"}]}";
    ctx->currentBody = ctx->originalBody;
    RequestStore::instance().saveRequest(*ctx);

    auto other = RequestContext::create("POST", "/v1/chat/completions");
    other->model = "gpt-4o";
    other->originalBody = "{\"messages\":[{\"role\":\"user\",\"content\":\"unrelated\"}]}";
    other->currentBody = other->originalBody;
    RequestStore::instance().saveRequest(*other);

    int total = 0;
    Json found = RequestStore::instance().searchRequests({{"q", "needle"}, {"limit", 10}}, total);
    REQUIRE(total == 1);
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].value("id", "") == ctx->id);
    REQUIRE(found[0].value("snippet", "").find("needle") != std::string::npos);

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("Database backup produces a file", "[database]") {
    std::string path = tempDbPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string backupPath = tempDbPath();
    DatabaseManager::instance().checkpoint();
    REQUIRE(DatabaseManager::instance().backupTo(backupPath, err));
    REQUIRE(fs::exists(backupPath));
    REQUIRE(fs::file_size(backupPath) > 0);

    DatabaseManager::instance().close();
    fs::remove(path);
    fs::remove(backupPath);
}
