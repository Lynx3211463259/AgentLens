#include <catch.hpp>
#include "agentlens/rules/RuleEngine.h"
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
struct DbFixture {
    std::string path;
    DbFixture() {
        path = (fs::temp_directory_path() / ("al_rules_" + generateId("db") + ".db")).string();
        DatabaseManager::instance().open(path, 2);
        std::string err;
        Migrations::run(err);
    }
    ~DbFixture() {
        DatabaseManager::instance().close();
        fs::remove(path);
    }
};
} // namespace

TEST_CASE("RuleEngine create/update/delete", "[rules]") {
    DbFixture fx;
    Json input = {
        {"name", "Block keyword"},
        {"priority", 10},
        {"matchMode", "all"},
        {"conditions", Json::array({{{"type", "keyword"}, {"op", "contains"}, {"value", "secret"}}})},
        {"actions", Json::array({{{"type", "block"}, {"params", Json::object()}}})}};
    Json created = RuleEngine::instance().createRule(input);
    REQUIRE(created.value("name", "") == "Block keyword");
    REQUIRE(created["conditions"].size() == 1);
    std::string id = created.value("id", "");
    REQUIRE_FALSE(id.empty());

    Json fetched = RuleEngine::instance().getRule(id);
    REQUIRE(fetched.value("priority", 0) == 10);

    Json updated = RuleEngine::instance().updateRule(id, {{"name", "Renamed"}, {"priority", 5}});
    REQUIRE(updated.value("name", "") == "Renamed");
    REQUIRE(updated.value("priority", 0) == 5);

    REQUIRE(RuleEngine::instance().deleteRule(id));
    REQUIRE(RuleEngine::instance().getRule(id).is_null());
}

TEST_CASE("RuleEngine evaluates conditions and applies actions", "[rules]") {
    DbFixture fx;
    // keyword contains "forbidden" -> block
    RuleEngine::instance().createRule({
        {"name", "Block forbidden"},
        {"priority", 1},
        {"matchMode", "all"},
        {"conditions", Json::array({{{"type", "keyword"}, {"op", "contains"}, {"value", "forbidden"}}})},
        {"actions", Json::array({{{"type", "block"}, {"params", Json::object()}}})}});

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = "{\"messages\":[{\"role\":\"user\",\"content\":\"this is forbidden content\"}]}";
    ctx->parsed = RequestParser::parse("/v1/chat/completions", ctx->currentBody);
    auto ev = RuleEngine::instance().evaluate(*ctx, "");
    REQUIRE(ev.matched);
    REQUIRE(ev.verdict == "block");
}

TEST_CASE("RuleEngine modify_model rewrites body", "[rules]") {
    DbFixture fx;
    RuleEngine::instance().createRule({
        {"name", "Downgrade"},
        {"priority", 1},
        {"matchMode", "all"},
        {"conditions", Json::array({{{"type", "model"}, {"op", "equals"}, {"value", "expensive"}}})},
        {"actions", Json::array({{{"type", "modify_model"}, {"params", {{"model", "cheap"}}}}})}});

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->model = "expensive";
    ctx->currentBody = "{\"model\":\"expensive\",\"messages\":[]}";
    ctx->parsed = RequestParser::parse("/v1/chat/completions", ctx->currentBody);
    auto ev = RuleEngine::instance().evaluate(*ctx, "");
    REQUIRE(ev.matched);
    REQUIRE(ctx->model == "cheap");
    REQUIRE(ctx->modified);
    Json body = Json::parse(ctx->currentBody);
    REQUIRE(body.value("model", "") == "cheap");
}

TEST_CASE("RuleEngine matchMode any", "[rules]") {
    DbFixture fx;
    RuleEngine::instance().createRule({
        {"name", "Any match"},
        {"priority", 1},
        {"matchMode", "any"},
        {"conditions", Json::array({
            {{"type", "keyword"}, {"op", "contains"}, {"value", "alpha"}},
            {{"type", "keyword"}, {"op", "contains"}, {"value", "beta"}}
        })},
        {"actions", Json::array({{{"type", "block"}, {"params", Json::object()}}})}});

    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->currentBody = "{\"messages\":[{\"role\":\"user\",\"content\":\"only beta here\"}]}";
    ctx->parsed = RequestParser::parse("/v1/chat/completions", ctx->currentBody);
    auto ev = RuleEngine::instance().evaluate(*ctx, "");
    REQUIRE(ev.matched); // one of two matched is enough
}

TEST_CASE("RuleEngine simulate reports matches without applying", "[rules]") {
    DbFixture fx;
    RuleEngine::instance().createRule({
        {"name", "Sim"},
        {"priority", 1},
        {"matchMode", "all"},
        {"conditions", Json::array({{{"type", "keyword"}, {"op", "contains"}, {"value", "hello"}}})},
        {"actions", Json::array({{{"type", "block"}, {"params", Json::object()}}})}});
    Json sample = Json::parse(R"({"model":"x","messages":[{"role":"user","content":"hello"}]})");
    Json sim = RuleEngine::instance().simulate("", sample, "/v1/chat/completions", "POST", "x");
    REQUIRE(sim.value("matched", false));
    REQUIRE(sim["rules"].size() == 1);
}
