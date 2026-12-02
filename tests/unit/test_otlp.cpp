#include <catch.hpp>
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/tracing/OtlpExporter.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("OTLP migration creates persistent export queue", "[otlp]") {
    std::string path = (fs::temp_directory_path() / ("al_otlp_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));
    REQUIRE(Migrations::currentVersion() == Migrations::targetVersion());

    auto table = DatabaseManager::instance().queryOne(
        "SELECT name FROM sqlite_master WHERE type='table' AND name='otel_export_queue'");
    REQUIRE_FALSE(table.is_null());

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}

TEST_CASE("OTLP payload builds server spans from stored requests", "[otlp]") {
    std::string path = (fs::temp_directory_path() / ("al_otlp_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = generateId("req");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO requests (id,project_id,trace_id,span_id,method,path,protocol,provider_id,model,"
        "status,state,created_at,updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, "p1", "0123456789abcdef0123456789abcdef", "0123456789abcdef",
         "POST", "/v1/chat/completions", "openai_chat", "prov1", "mock-model",
         "COMPLETED", "COMPLETED", now, now});
    DatabaseManager::instance().execute(
        "INSERT INTO responses (id,request_id,status_code,usage_json,latency_ms,created_at) "
        "VALUES (?,?,?,?,?,?)",
        {generateId("resp"), id, 200,
         Json{{"prompt_tokens", 4}, {"completion_tokens", 2}}.dump(), 120, now});

    Json payload = OtlpExporter::buildPayload({id}, "test-service");
    REQUIRE(payload.contains("resourceSpans"));
    REQUIRE(payload["resourceSpans"].size() == 1);
    auto& rs = payload["resourceSpans"][0];
    REQUIRE(rs["resource"]["attributes"][0]["value"]["stringValue"] == "test-service");
    REQUIRE(rs["scopeSpans"][0]["spans"].size() == 1);
    auto& span = rs["scopeSpans"][0]["spans"][0];
    REQUIRE(span["traceId"] == "0123456789abcdef0123456789abcdef");
    REQUIRE(span["spanId"] == "0123456789abcdef");
    REQUIRE(span["name"] == "POST /v1/chat/completions");
    REQUIRE_FALSE(span["attributes"].empty());

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}

TEST_CASE("OTLP queue stores completed requests for retry", "[otlp]") {
    std::string path = (fs::temp_directory_path() / ("al_otlp_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string id = generateId("req");
    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO requests (id,method,path,status,state,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?)",
        {id, "POST", "/v1/chat/completions", "COMPLETED", "COMPLETED", now, now});
    OtlpExporter::instance().enqueue(id, Json{{"statusCode", 200}});
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM otel_export_queue WHERE request_id=?", {id});
    REQUIRE_FALSE(row.is_null());
    REQUIRE(row.value("status", "") == "queued");
    REQUIRE(row.value("attempts", 0) == 0);

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}
