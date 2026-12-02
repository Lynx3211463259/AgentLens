#include <catch.hpp>
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/export/Exporter.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
std::string tempPath() {
    return (fs::temp_directory_path() / ("agentlens_export_" + generateId("db") + ".db")).string();
}

std::string seedRequest(const std::string& body) {
    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->model = "gpt-4o";
    ctx->originalBody = body;
    ctx->currentBody = body;
    RequestStore::instance().saveRequest(*ctx);
    ResponseRecord resp;
    resp.requestId = ctx->id;
    resp.statusCode = 200;
    resp.headers = Json::array({{{"name", "Authorization"}, {"value", "Bearer sk-secret-123456789"}}});
    resp.body = R"({"choices":[{"message":{"content":"hello"}}]})";
    RequestStore::instance().saveResponse(resp);
    return ctx->id;
}
} // namespace

TEST_CASE("Exporter resolves filters and serializes JSONL with masked bodies", "[export]") {
    std::string path = tempPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = seedRequest(R"({"api_key":"sk-secret-123456789","messages":[]})");
    Json ids = Exporter::instance().resolveRequests(Json{{"model", "gpt-4o"}});
    REQUIRE(ids.size() == 1);
    REQUIRE(ids[0].get<std::string>() == id);

    std::string out = Exporter::instance().serialize(ids, Json{{"format", "jsonl"}, {"masking", true}});
    REQUIRE(out.find("\"type\":\"request\"") != std::string::npos);
    REQUIRE(out.find("sk-secret-123456789") == std::string::npos);
    REQUIRE(out.find("****") != std::string::npos);

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("Exporter serializes HAR 1.2 with timings", "[export]") {
    std::string path = tempPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = seedRequest(R"({"messages":[]})");
    std::string out = Exporter::instance().serialize(Json::array({id}),
        Json{{"format", "har"}, {"masking", true}, {"includeResponse", true}});
    Json har = Json::parse(out);
    REQUIRE(har.value("log", Json::object()).value("version", "") == "1.2");
    REQUIRE(har["log"]["entries"].size() == 1);
    REQUIRE(har["log"]["entries"][0].contains("timings"));
    REQUIRE(har["log"]["entries"][0]["response"]["status"] == 200);
    REQUIRE(out.find("Bearer sk-secret") == std::string::npos);

    DatabaseManager::instance().close();
    fs::remove(path);
}

TEST_CASE("Export jobs table exists after latest migration", "[export]") {
    std::string path = tempPath();
    REQUIRE(DatabaseManager::instance().open(path, 2));
    std::string err;
    REQUIRE(Migrations::run(err));
    REQUIRE(Migrations::targetVersion() >= 5);
    auto cols = DatabaseManager::instance().query("PRAGMA table_info(export_jobs)");
    REQUIRE(cols.size() >= 10);
    DatabaseManager::instance().close();
    fs::remove(path);
}
