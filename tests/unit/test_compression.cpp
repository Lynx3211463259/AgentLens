#include <catch.hpp>
#include "agentlens/analytics/ContextCompactor.h"
#include "agentlens/core/ConfigManager.h"

using namespace agentlens;

namespace {
Json makeModel(int mainWindow, bool oneM = false) {
    ModelRecord m;
    m.modelId = "claude-test";
    m.settings = Json{{"context", {{"main", mainWindow}, {"oneM", {{"main", oneM}}}}}};
    return m.settings;
}
Json textMsg(const std::string& role, const std::string& text) {
    return Json{{"role", role}, {"content", text}};
}
} // namespace

TEST_CASE("ContextCompactor window and threshold math matches cc-haha", "[compression]") {
    auto& cc = ContextCompactor::instance();

    ModelRecord big;
    big.modelId = "claude-test";
    big.settings = makeModel(200000);
    int window = cc.contextWindowFor(big);
    REQUIRE(window == 200000);
    int effective = cc.effectiveWindowFor(window, 0);
    // reserved = min(20000, floor(200000*0.25)=50000) = 20000
    REQUIRE(effective == 180000);
    // buffer = min(13000, floor(180000/3)=60000) = 13000
    REQUIRE(cc.thresholdFor(effective) == 167000);

    ModelRecord small;
    small.modelId = "claude-test";
    small.settings = makeModel(16000);
    int w2 = cc.contextWindowFor(small);
    REQUIRE(w2 == 16000);
    int eff2 = cc.effectiveWindowFor(w2, 0);
    // reserved = min(20000, 4000) = 4000
    REQUIRE(eff2 == 12000);
    // buffer = min(13000, 4000) = 4000
    REQUIRE(cc.thresholdFor(eff2) == 8000);

    ModelRecord oneM;
    oneM.modelId = "claude-test";
    oneM.settings = makeModel(200000, true);
    REQUIRE(cc.contextWindowFor(oneM) == 1000000);
}

TEST_CASE("ContextCompactor inherits the main window for blank aliases", "[compression]") {
    auto& cc = ContextCompactor::instance();
    // No alias/fallback keys: everything inherits context.main.
    ModelRecord m;
    m.modelId = "claude-sonnet-test";
    m.settings = Json{{"context", {{"main", 300000}}}};
    REQUIRE(cc.contextWindowFor(m) == 300000);

    // Explicit zero alias still falls back to main.
    m.settings = Json{{"context", {{"main", 300000}, {"sonnet", 0}}}};
    REQUIRE(cc.contextWindowFor(m) == 300000);

    // Non-zero alias wins over main.
    m.settings = Json{{"context", {{"main", 300000}, {"sonnet", 500000}}}};
    REQUIRE(cc.contextWindowFor(m) == 500000);

    // A blank main but a set fallback uses the fallback value.
    m.settings = Json{{"context", {{"fallback", 250000}}}};
    REQUIRE(cc.contextWindowFor(m) == 250000);

    // Nothing set: fall back to contextLength, then the configured default.
    m.settings = Json::object();
    m.contextLength = 123456;
    REQUIRE(cc.contextWindowFor(m) == 123456);
    m.contextLength = 0;
    REQUIRE(cc.contextWindowFor(m) == 200000);
}

TEST_CASE("ContextCompactor skips when below threshold", "[compression]") {
    ModelRecord m;
    m.modelId = "claude-test";
    m.settings = makeModel(200000);
    Json body = Json{{"model", "claude-test"},
                     {"messages", Json::array({textMsg("user", "hi"),
                                               textMsg("assistant", "hello")})}};
    auto r = ContextCompactor::instance().maybeCompact(body, m, "auto");
    REQUIRE_FALSE(r.applied);
    REQUIRE(r.skipped);
    REQUIRE(r.reason == "below threshold");
}

TEST_CASE("ContextCompactor rewrites head into a summary message", "[compression]") {
    ModelRecord m;
    m.modelId = "claude-test";
    m.settings = makeModel(4000); // small window => threshold 2000 tokens

    // 25 conversation messages of ~400 chars each (~100 tokens) => > 2000 tokens.
    std::string big(400, 'a');
    Json msgs = Json::array();
    msgs.push_back(Json{{"role", "system"}, {"content", "You are a helpful agent."}});
    for (int i = 0; i < 25; ++i) {
        msgs.push_back(textMsg(i % 2 == 0 ? "user" : "assistant", big + std::to_string(i)));
    }
    Json body = Json{{"model", "claude-test"}, {"messages", msgs}};

    auto r = ContextCompactor::instance().maybeCompact(body, m, "auto");
    REQUIRE(r.applied);
    REQUIRE(r.preTokens >= r.threshold);
    REQUIRE(r.messagesSummarized > 0);
    REQUIRE(r.postTokens < r.preTokens);

    const Json& out = r.newBody["messages"];
    // System message preserved at the head.
    REQUIRE(out[0].value("role", "") == "system");
    // Followed by the injected summary user message.
    REQUIRE(out[1].value("role", "") == "user");
    REQUIRE(out[1].value("content", "").find("This session is being continued") != std::string::npos);
    // Kept window is capped by maxKeptMessages (default 8).
    REQUIRE(r.messagesAfter == 1 /*system*/ + 1 /*summary*/ + 8 /*kept*/);
}

TEST_CASE("ContextCompactor honors the disabled switch", "[compression]") {
    ConfigManager::instance().set("compression.enabled", false);
    ModelRecord m;
    m.modelId = "claude-test";
    m.settings = makeModel(4000);
    std::string big(400, 'a');
    Json msgs = Json::array();
    for (int i = 0; i < 30; ++i) msgs.push_back(textMsg(i % 2 ? "assistant" : "user", big));
    Json body = Json{{"messages", msgs}};
    auto r = ContextCompactor::instance().maybeCompact(body, m, "auto");
    REQUIRE_FALSE(r.applied);
    REQUIRE(r.skipped);
    ConfigManager::instance().set("compression.enabled", true);
}
