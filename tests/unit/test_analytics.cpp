#include <catch.hpp>
#include "agentlens/analytics/TokenAnalyzer.h"
#include "agentlens/analytics/CostAnalyzer.h"

using namespace agentlens;

TEST_CASE("TokenAnalyzer estimates ASCII text tokens", "[analytics]") {
    // ~4 chars/token heuristic
    REQUIRE(TokenAnalyzer::instance().estimateTextTokens("") == 0);
    int t = TokenAnalyzer::instance().estimateTextTokens("Hello world, this is a test.");
    REQUIRE(t >= 6);
    REQUIRE(t <= 10);
}

TEST_CASE("TokenAnalyzer estimates CJK text", "[analytics]") {
    // 5 CJK chars -> ~5 tokens (each counted individually)
    std::string cjk = "你好世界啊";
    int t = TokenAnalyzer::instance().estimateTextTokens(cjk);
    REQUIRE(t >= 5);
}

TEST_CASE("TokenAnalyzer estimates messages", "[analytics]") {
    Json messages = Json::parse(R"([
        {"role":"system","content":"You are helpful."},
        {"role":"user","content":"What is the capital of France?"}
    ])");
    int t = TokenAnalyzer::instance().estimateMessagesTokens(messages);
    REQUIRE(t > 0);
}

TEST_CASE("TokenAnalyzer merges provider usage with precedence", "[analytics]") {
    TokenEstimate est;
    est.inputTokens = 100;
    est.outputTokens = 50;
    est.totalTokens = 150;
    est.source = "estimate";

    Json usage = Json::parse(R"({"prompt_tokens":12,"completion_tokens":8,"total_tokens":20})");
    auto merged = TokenAnalyzer::instance().mergeProviderUsage(est, usage);
    REQUIRE(merged.source == "provider");
    REQUIRE(merged.inputTokens == 12);
    REQUIRE(merged.outputTokens == 8);
    REQUIRE(merged.totalTokens == 20);
}

TEST_CASE("TokenAnalyzer keeps estimate when no provider usage", "[analytics]") {
    TokenEstimate est;
    est.inputTokens = 7;
    est.source = "estimate";
    auto merged = TokenAnalyzer::instance().mergeProviderUsage(est, Json::object());
    REQUIRE(merged.source == "estimate");
    REQUIRE(merged.inputTokens == 7);
}

TEST_CASE("CostAnalyzer computes per-1M-token cost", "[analytics]") {
    TokenEstimate t;
    t.inputTokens = 1'000'000;
    t.outputTokens = 500'000;
    auto cb = CostAnalyzer::instance().compute(t, 3.0, 6.0, 0.0, 0.0, "per_1m_tokens", "USD");
    REQUIRE(cb.priced);
    REQUIRE(cb.inputCost == Approx(3.0));
    REQUIRE(cb.outputCost == Approx(3.0));
    REQUIRE(cb.totalCost == Approx(6.0));
}

TEST_CASE("CostAnalyzer marks unpriced when no prices", "[analytics]") {
    TokenEstimate t;
    t.inputTokens = 1000;
    auto cb = CostAnalyzer::instance().compute(t, 0.0, 0.0, 0.0, 0.0, "per_1m_tokens", "USD");
    REQUIRE_FALSE(cb.priced);
    REQUIRE(cb.totalCost == Approx(0.0));
}

TEST_CASE("CostAnalyzer supports per-1k-token unit", "[analytics]") {
    TokenEstimate t;
    t.inputTokens = 2000;
    auto cb = CostAnalyzer::instance().compute(t, 0.01, 0.0, 0.0, 0.0, "per_1k_tokens", "USD");
    REQUIRE(cb.priced);
    REQUIRE(cb.inputCost == Approx(0.02));
}
