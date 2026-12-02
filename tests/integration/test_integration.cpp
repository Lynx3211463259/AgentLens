#define CATCH_CONFIG_MAIN
#include <catch.hpp>

#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/rules/RuleEngine.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/testing/ScenarioRunner.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/JsonUtil.h"

#include <filesystem>
#include <thread>
#include <chrono>

using namespace agentlens;
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Shared fixture: a fresh temp database migrated to current schema.
// ---------------------------------------------------------------------------
namespace {
struct Env {
    std::string dbPath;
    Env() {
        dbPath = (fs::temp_directory_path() / ("al_it_" + generateId("db") + ".db")).string();
        REQUIRE(DatabaseManager::instance().open(dbPath, 4));
        std::string err;
        REQUIRE(Migrations::run(err));
        // Deterministic config: auto mode, no auth.
        ConfigManager::instance().set("interception.mode", "auto");
        InterceptionQueue::instance().setMode(InterceptionMode::Auto);
        MockManager::instance().setEnabled(false);
    }
    ~Env() {
        DatabaseManager::instance().close();
        std::error_code ec;
        fs::remove(dbPath, ec);
        fs::remove(dbPath + "-wal", ec);
        fs::remove(dbPath + "-shm", ec);
    }
};
} // namespace

TEST_CASE("Provider + model CRUD through ProviderManager", "[integration][provider]") {
    Env env;
    Json prov = ProviderManager::instance().createProvider({
        {"name", "Mock Provider"},
        {"baseUrl", "http://127.0.0.1:19000/v1"},
        {"protocol", "openai"},
        {"apiKey", "sk-test-key-123456"}
    });
    std::string pid = prov.value("id", "");
    REQUIRE_FALSE(pid.empty());
    REQUIRE(prov.value("hasKey", false));

    Json model = ProviderManager::instance().createModel({
        {"providerId", pid},
        {"modelId", "mock-model"},
        {"name", "Mock Model"},
        {"priceInput", 0.5},
        {"priceOutput", 1.5}
    });
    REQUIRE_FALSE(model.value("id", "").empty());

    auto models = ProviderManager::instance().listModels(pid);
    REQUIRE(models.size() == 1);
    REQUIRE(models[0].value("modelId", "") == "mock-model");

    // Key must be decryptable after storage
    std::string key;
    REQUIRE(ProviderManager::instance().getDecryptedKey(pid, key));
    REQUIRE(key == "sk-test-key-123456");

    // Resolve by model name
    ProviderRecord rp;
    ModelRecord rm;
    REQUIRE(ProviderManager::instance().resolve("mock-model", "", rp, rm));
    REQUIRE(rp.id == pid);
    REQUIRE(rm.modelId == "mock-model");

    REQUIRE(ProviderManager::instance().deleteModel(model.value("id", "")));
    REQUIRE(ProviderManager::instance().deleteProvider(pid));
}

TEST_CASE("End-to-end mock proxy pipeline persists request, response, usage", "[integration][proxy]") {
    Env env;
    MockManager::instance().setEnabled(true);
    ConfigManager::instance().set("interception.mode", "mock");

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = R"({"model":"mock-model","messages":[{"role":"user","content":"hello there"}]})";
    ctx->originalBody = ctx->currentBody;

    ProxyResult r = ProxyEngine::instance().process(ctx, false, nullptr);
    REQUIRE(r.statusCode == 200);
    REQUIRE_FALSE(r.body.empty());

    // Request persisted with mocked flag
    Json stored = RequestStore::instance().getRequest(ctx->id, true);
    REQUIRE_FALSE(stored.is_null());
    REQUIRE(stored.value("mocked", false));
    REQUIRE(stored.value("state", "") == "MOCKED");

    // Response persisted
    Json resp = RequestStore::instance().getResponseForRequest(ctx->id);
    REQUIRE_FALSE(resp.is_null());
    REQUIRE(resp.value("statusCode", 0) == 200);

    // Usage row created
    auto usage = DatabaseManager::instance().query(
        "SELECT * FROM api_usage WHERE request_id=?", {ctx->id});
    REQUIRE(usage.size() >= 1);

    // Trace span recorded
    auto spans = DatabaseManager::instance().query(
        "SELECT * FROM trace_spans WHERE request_id=?", {ctx->id});
    REQUIRE(spans.size() >= 1);

    MockManager::instance().setEnabled(false);
    ConfigManager::instance().set("interception.mode", "auto");
}

TEST_CASE("Rule blocks request end-to-end and does not forward", "[integration][rules]") {
    Env env;
    RuleEngine::instance().createRule({
        {"name", "Block secret"},
        {"priority", 1},
        {"matchMode", "all"},
        {"conditions", Json::array({{{"type", "keyword"}, {"op", "contains"}, {"value", "secret-token"}}})},
        {"actions", Json::array({{{"type", "block"}, {"params", Json::object()}}})}});

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = R"({"model":"x","messages":[{"role":"user","content":"leak secret-token now"}]})";
    ctx->originalBody = ctx->currentBody;

    ProxyResult r = ProxyEngine::instance().process(ctx, false, nullptr);
    REQUIRE(r.statusCode == 403);

    Json stored = RequestStore::instance().getRequest(ctx->id, false);
    REQUIRE(stored.value("state", "") == "BLOCKED");
}

TEST_CASE("Interception release with edited body marks request modified", "[integration][interception]") {
    Env env;
    MockManager::instance().setEnabled(true);
    ConfigManager::instance().set("interception.mode", "review_all");
    InterceptionQueue::instance().setMode(InterceptionMode::ReviewAll);

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = R"({"model":"mock-model","messages":[{"role":"user","content":"original"}]})";
    ctx->originalBody = ctx->currentBody;

    // Run the pipeline in a worker thread; it will block awaiting a decision.
    ProxyResult result;
    std::thread worker([&]() {
        result = ProxyEngine::instance().process(ctx, false, nullptr);
    });

    // Wait for the request to appear in the pending queue.
    bool seen = false;
    for (int i = 0; i < 100; ++i) {
        if (InterceptionQueue::instance().pendingCount() > 0) { seen = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    REQUIRE(seen);

    // Release with a modified body.
    std::string edited = R"({"model":"mock-model","messages":[{"role":"user","content":"EDITED"}]})";
    REQUIRE(InterceptionQueue::instance().decide(ctx->id, "release", edited, Json::object()));

    worker.join();
    REQUIRE(result.statusCode == 200);

    Json stored = RequestStore::instance().getRequest(ctx->id, true);
    REQUIRE(stored.value("intercepted", false));
    REQUIRE(stored.value("modified", false));

    // Two versions: original + reviewer-modified
    Json versions = RequestStore::instance().listRequestVersions(ctx->id);
    REQUIRE(versions.size() >= 2);

    // Interception queue persisted a pending snapshot with the request payload.
    auto snapshots = DatabaseManager::instance().query(
        "SELECT * FROM interception_events WHERE request_id=?", {ctx->id});
    REQUIRE(snapshots.size() >= 1);
    Json payload = parseJsonOrDefault(snapshots[0].value("payload_json", "{}"), Json::object());
    REQUIRE(payload.value("model", "") == "mock-model");

    InterceptionQueue::instance().setMode(InterceptionMode::Auto);
    ConfigManager::instance().set("interception.mode", "auto");
    MockManager::instance().setEnabled(false);
}

TEST_CASE("ScenarioRunner runs cases against mock and reports pass/fail", "[integration][scenario]") {
    Env env;
    MockManager::instance().setEnabled(true);

    Json scen = ScenarioRunner::instance().createScenario({{"name", "IT Scenario"}});
    std::string sid = scen.value("id", "");
    REQUIRE_FALSE(sid.empty());

    ScenarioRunner::instance().addCase(sid, {
        {"name", "passes"},
        {"model", "mock-model"},
        {"input", {{"path", "/v1/chat/completions"},
                   {"body", {{"model", "mock-model"}, {"messages", Json::array()}}}}},
        {"expect", {{"statusCode", 200}}}
    });

    Json run = ScenarioRunner::instance().runScenario(sid, {{"useMock", true}});
    REQUIRE(run.value("total", 0) == 1);
    REQUIRE(run.value("passed", 0) == 1);
    REQUIRE(run.value("failed", 0) == 0);

    MockManager::instance().setEnabled(false);
}

TEST_CASE("Mock proxy persists response headers and request tool definitions", "[integration][proxy][tools]") {
    Env env;
    MockManager::instance().setEnabled(true);
    ConfigManager::instance().set("interception.mode", "mock");

    // Request declares a tool so tool_definitions should be persisted.
    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = R"({"model":"mock-model","messages":[{"role":"user","content":"use a tool"}],)"
                       R"("tools":[{"type":"function","function":{"name":"get_weather","description":"Weather lookup",)"
                       R"("parameters":{"type":"object","properties":{"city":{"type":"string"}}}}}]})";
    ctx->originalBody = ctx->currentBody;

    ProxyResult r = ProxyEngine::instance().process(ctx, false, nullptr);
    REQUIRE(r.statusCode == 200);

    // Response record carries the persisted headers (Content-Type at minimum).
    Json resp = RequestStore::instance().getResponseForRequest(ctx->id);
    REQUIRE_FALSE(resp.is_null());
    Json headers = resp.value("headers", Json::array());
    REQUIRE(headers.is_array());
    REQUIRE(headers.size() >= 1);

    // Tool definition and tool result persisted for the tool view.
    auto defs = DatabaseManager::instance().query(
        "SELECT * FROM tool_definitions WHERE request_id=?", {ctx->id});
    REQUIRE(defs.size() == 1);
    REQUIRE(defs[0].value("name", "") == "get_weather");

    // A second request carrying a tool result should persist it with request attribution.
    auto ctx2 = RequestContext::create("POST", "/v1/chat/completions");
    ctx2->currentBody = R"({"model":"mock-model","messages":[{"role":"tool","tool_call_id":"call_1","content":"sunny"}]})";
    ctx2->originalBody = ctx2->currentBody;
    ProxyResult r2 = ProxyEngine::instance().process(ctx2, false, nullptr);
    REQUIRE(r2.statusCode == 200);
    auto results = DatabaseManager::instance().query(
        "SELECT * FROM tool_call_results WHERE request_id=? AND tool_call_id=?", {ctx2->id, "call_1"});
    REQUIRE(results.size() == 1);
    REQUIRE(results[0].value("result_text", "") == "sunny");

    MockManager::instance().setEnabled(false);
    ConfigManager::instance().set("interception.mode", "auto");
}
