#include <catch.hpp>
#include "agentlens/mock/MockManager.h"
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
        path = (fs::temp_directory_path() / ("al_mock_" + generateId("db") + ".db")).string();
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

TEST_CASE("MockManager global toggle", "[mock]") {
    MockManager::instance().setEnabled(true);
    REQUIRE(MockManager::instance().enabled());
    MockManager::instance().setEnabled(false);
    REQUIRE_FALSE(MockManager::instance().enabled());
}

TEST_CASE("MockManager scenario CRUD and step resolution", "[mock]") {
    DbFixture fx;
    Json scenario = MockManager::instance().createScenario({
        {"name", "Test Scenario"},
        {"description", "unit test"},
        {"enabled", true},
        {"match", {{"body_contains", "trigger"}}}
    });
    std::string sid = scenario.value("id", "");
    REQUIRE_FALSE(sid.empty());

    MockManager::instance().addStep(sid, {
        {"kind", "text"}, {"statusCode", 200}, {"body", "MOCK RESPONSE"}, {"delayMs", 0}
    });
    Json steps = MockManager::instance().listSteps(sid);
    REQUIRE(steps.size() == 1);

    // Matching request resolves to the mock step
    Json resolved = MockManager::instance().resolveForRequest(
        "", "{\"messages\":[{\"content\":\"trigger this\"}]}", "/v1/chat/completions", "m");
    REQUIRE(resolved.value("matched", false));
    REQUIRE(resolved.value("statusCode", 0) == 200);
    REQUIRE(resolved.value("body", "").find("MOCK RESPONSE") != std::string::npos);

    // Non-matching request does not match
    Json noMatch = MockManager::instance().resolveForRequest(
        "", "{\"messages\":[{\"content\":\"nothing\"}]}", "/v1/chat/completions", "m");
    REQUIRE_FALSE(noMatch.value("matched", false));

    MockManager::instance().resetScenario(sid);
    REQUIRE(MockManager::instance().deleteScenario(sid));
}

TEST_CASE("MockManager fault injection builds responses", "[mock]") {
    Json err = MockManager::instance().buildFault("http_error", {{"statusCode", 503}}, "m", "openai_chat");
    REQUIRE(err.value("statusCode", 0) == 503);

    Json invalid = MockManager::instance().buildFault("invalid_json", Json::object(), "m", "openai_chat");
    REQUIRE(invalid.value("statusCode", 200) == 200);
    REQUIRE_FALSE(invalid.value("body", "").empty());
}

TEST_CASE("buildTextResponse shapes OpenAI response", "[mock]") {
    std::string body = buildTextResponse("gpt-4o", "Hello!", "openai_chat");
    Json j = Json::parse(body);
    REQUIRE(j.value("model", "") == "gpt-4o");
    REQUIRE(j.contains("choices"));
    REQUIRE(j["choices"][0]["message"].value("content", "") == "Hello!");
}
