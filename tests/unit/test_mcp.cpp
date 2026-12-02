#include <catch.hpp>
#include "agentlens/parser/RequestParser.h"
#include "agentlens/utils/JsonUtil.h"

using namespace agentlens;

TEST_CASE("MCP JSON-RPC requests are normalized", "[mcp]") {
    std::string body = R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"search","arguments":{"q":"x"}}})";
    auto pr = RequestParser::parse("/mcp", body);
    REQUIRE(pr.protocol == "mcp");
    REQUIRE(pr.parsed);
    REQUIRE(pr.messages.size() == 1);
    REQUIRE(pr.messages[0].toolCalls.size() == 1);
    REQUIRE(pr.messages[0].toolCalls[0].id == "7");
    REQUIRE(pr.messages[0].toolCalls[0].name == "search");

    Json batch = Json::array({Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}},
                              Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}});
    auto bpr = RequestParser::parse("/mcp", batch.dump());
    REQUIRE(bpr.protocol == "mcp");
    REQUIRE(bpr.stream);
    REQUIRE(bpr.messages.size() == 2);
}

TEST_CASE("MCP JSON-RPC responses are normalized", "[mcp]") {
    Json response = {{"jsonrpc", "2.0"}, {"id", 7},
                     {"result", {{"content", Json::array({Json{{"type", "text"}, {"text", "hello"}}})}}}};
    auto pr = ResponseParser::parse("mcp", response.dump());
    REQUIRE(pr.protocol == "mcp");
    REQUIRE(pr.parsed);
    REQUIRE(pr.assistantText == "hello");
    REQUIRE(pr.finishReason == "success");

    Json tools = {{"jsonrpc", "2.0"}, {"id", 1},
                  {"result", {{"tools", Json::array({Json{{"name", "search"}, {"description", "find"}}})}}}};
    auto tpr = ResponseParser::parse("mcp", tools.dump());
    REQUIRE(tpr.toolCalls.size() == 1);
    REQUIRE(tpr.toolCalls[0].name == "search");
}
