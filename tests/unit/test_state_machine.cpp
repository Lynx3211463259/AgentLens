#include <catch.hpp>
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/interceptor/InterceptionQueue.h"

using namespace agentlens;

TEST_CASE("RequestState string round-trips", "[state]") {
    std::vector<RequestState> states = {
        RequestState::Received, RequestState::Parsing, RequestState::Validating,
        RequestState::WaitingForRules, RequestState::Blocked, RequestState::WaitingForUser,
        RequestState::Modified, RequestState::Released, RequestState::Forwarding,
        RequestState::ReceivingResponse, RequestState::ProcessingResponse,
        RequestState::WaitingForResponseReview, RequestState::ReturningToAgent,
        RequestState::Completed, RequestState::Failed, RequestState::Cancelled,
        RequestState::Timeout, RequestState::Mocked, RequestState::Rejected,
        RequestState::StreamInterrupted};
    for (auto s : states) {
        std::string name = stateToString(s);
        REQUIRE_FALSE(name.empty());
        REQUIRE(stateFromString(name) == s);
    }
}

TEST_CASE("Unknown state falls back to Received", "[state]") {
    REQUIRE(stateFromString("NONSENSE") == RequestState::Received);
}

TEST_CASE("RequestContext create initializes identifiers", "[state]") {
    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    REQUIRE_FALSE(ctx->id.empty());
    REQUIRE_FALSE(ctx->traceId.empty());
    REQUIRE_FALSE(ctx->spanId.empty());
    REQUIRE(ctx->method == "POST");
    REQUIRE(ctx->path == "/v1/chat/completions");
    REQUIRE(ctx->state == RequestState::Received);
    REQUIRE(ctx->createdAt > 0);
    REQUIRE(ctx->cancelFlag != nullptr);
}

TEST_CASE("RequestContext setState updates timestamp", "[state]") {
    auto ctx = RequestContext::create("GET", "/x");
    int64_t before = ctx->updatedAt;
    ctx->setState(RequestState::Completed);
    REQUIRE(ctx->state == RequestState::Completed);
    REQUIRE(ctx->updatedAt >= before);
}

TEST_CASE("RequestContext toJson contains core fields", "[state]") {
    auto ctx = RequestContext::create("POST", "/v1/chat/completions");
    ctx->model = "gpt-4o";
    ctx->stream = true;
    Json j = ctx->toJson(true);
    REQUIRE(j.value("id", "") == ctx->id);
    REQUIRE(j.value("model", "") == "gpt-4o");
    REQUIRE(j.value("stream", false) == true);
    REQUIRE(j.value("state", "") == "RECEIVED");
}

TEST_CASE("InterceptionMode string round-trips", "[state]") {
    std::vector<InterceptionMode> modes = {
        InterceptionMode::Auto, InterceptionMode::ReviewAll, InterceptionMode::Rules,
        InterceptionMode::Selective, InterceptionMode::Block, InterceptionMode::Mock};
    for (auto m : modes) {
        std::string s = interceptionModeToString(m);
        REQUIRE_FALSE(s.empty());
        REQUIRE(interceptionModeFromString(s) == m);
    }
}
