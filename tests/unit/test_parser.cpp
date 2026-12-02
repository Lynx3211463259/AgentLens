#include <catch.hpp>
#include "agentlens/parser/RequestParser.h"
#include "agentlens/parser/SseParser.h"

using namespace agentlens;

TEST_CASE("RequestParser parses OpenAI chat requests", "[parser]") {
    std::string body = R"({
        "model": "gpt-4o",
        "stream": true,
        "messages": [
            {"role": "system", "content": "You are helpful."},
            {"role": "user", "content": "Hello"}
        ],
        "temperature": 0.7
    })";
    auto pr = RequestParser::parse("/v1/chat/completions", body);
    REQUIRE(pr.parsed);
    REQUIRE(pr.protocol == "openai_chat");
    REQUIRE(pr.model == "gpt-4o");
    REQUIRE(pr.stream == true);
    REQUIRE(pr.systemPrompt == "You are helpful.");
    REQUIRE(pr.messages.size() == 2);
    REQUIRE(pr.messages[1].role == "user");
    REQUIRE(pr.messages[1].content == "Hello");
    REQUIRE(pr.parameters.value("temperature", 0.0) == Approx(0.7));
}

TEST_CASE("RequestParser detects multimodal content", "[parser]") {
    std::string body = R"({
        "model": "gpt-4o",
        "messages": [{"role":"user","content":[
            {"type":"text","text":"describe"},
            {"type":"image_url","image_url":{"url":"http://x/y.png"}}
        ]}]
    })";
    auto pr = RequestParser::parse("/v1/chat/completions", body);
    REQUIRE(pr.parsed);
    REQUIRE(pr.hasMultimodal);
    REQUIRE(pr.messages[0].content.find("describe") != std::string::npos);
}

TEST_CASE("RequestParser parses tool calls", "[parser]") {
    std::string body = R"({
        "model": "gpt-4o",
        "messages": [
            {"role":"assistant","content":null,"tool_calls":[
                {"id":"call_1","type":"function","function":{"name":"get_weather","arguments":"{\"city\":\"Paris\"}"}}
            ]},
            {"role":"tool","tool_call_id":"call_1","content":"sunny"}
        ],
        "tools":[{"type":"function","function":{"name":"get_weather","description":"weather","parameters":{}}}]
    })";
    auto pr = RequestParser::parse("/v1/chat/completions", body);
    REQUIRE(pr.parsed);
    REQUIRE(pr.messages[0].toolCalls.size() == 1);
    REQUIRE(pr.messages[0].toolCalls[0].name == "get_weather");
    REQUIRE(pr.tools.size() == 1);
    REQUIRE(pr.tools[0].name == "get_weather");
}

TEST_CASE("RequestParser detects protocols", "[parser]") {
    REQUIRE(RequestParser::detectProtocol("/v1/chat/completions", Json::object()) == "openai_chat");
    REQUIRE(RequestParser::detectProtocol("/v1/responses", Json::object()) == "openai_responses");
    Json geminiBody = Json::parse(R"({"contents":[{"parts":[{"text":"hi"}]}]})");
    REQUIRE(RequestParser::detectProtocol("/v1beta/models/gemini:generateContent", geminiBody) == "gemini");
    REQUIRE(RequestParser::detectProtocol("/v1beta/models/gemini-2.0-flash:streamGenerateContent", geminiBody) == "gemini");
    // Anthropic /v1/messages with system prompt and content blocks.
    Json anthBody = Json::parse(R"({"model":"claude-3","system":"be helpful","messages":[{"role":"user","content":[{"type":"text","text":"hi"}]}]})");
    REQUIRE(RequestParser::detectProtocol("/v1/messages", anthBody) == "anthropic");
    REQUIRE(RequestParser::detectProtocol("/v1/messages", Json::object()) == "openai_chat");
}

TEST_CASE("RequestParser parses Anthropic messages, system, tools", "[parser]") {
    std::string body = R"({
        "model":"claude-3-5-sonnet","max_tokens":1024,
        "system":[{"type":"text","text":"You are Claude."}],
        "messages":[
            {"role":"user","content":[{"type":"text","text":"weather?"}]},
            {"role":"assistant","content":[
                {"type":"tool_use","id":"tu_1","name":"get_weather","input":{"city":"Paris"}}
            ]},
            {"role":"user","content":[
                {"type":"tool_result","tool_use_id":"tu_1","content":"sunny"}
            ]}
        ],
        "tools":[{"name":"get_weather","description":"lookup","input_schema":{"type":"object"}}],
        "thinking":{"type":"enabled","budget_tokens":500}
    })";
    auto pr = RequestParser::parse("/v1/messages", body);
    REQUIRE(pr.parsed);
    REQUIRE(pr.protocol == "anthropic");
    REQUIRE(pr.systemPrompt == "You are Claude.");
    REQUIRE(pr.model == "claude-3-5-sonnet");
    REQUIRE(pr.tools.size() == 1);
    // Index 0 is the synthetic system message.
    REQUIRE(pr.messages[2].toolCalls.size() == 1);
    REQUIRE(pr.messages[2].toolCalls[0].name == "get_weather");
    REQUIRE(pr.messages[3].toolCallId == "tu_1");
    REQUIRE(pr.parameters.contains("thinking"));
}

TEST_CASE("RequestParser parses Gemini path model, stream, thought", "[parser]") {
    std::string body = R"({
        "contents":[
            {"role":"user","parts":[{"text":"hello"}]},
            {"role":"model","parts":[{"thought":true,"text":"reasoning"},{"functionCall":{"name":"f","args":{"x":1}}}]},
            {"role":"user","parts":[{"functionResponse":{"name":"f","response":{"ok":true}}}]}
        ],
        "systemInstruction":{"parts":[{"text":"sys"}]},
        "generationConfig":{"temperature":0.2}
    })";
    auto pr = RequestParser::parse("/v1beta/models/gemini-2.0-flash:streamGenerateContent", body);
    REQUIRE(pr.parsed);
    REQUIRE(pr.protocol == "gemini");
    REQUIRE(pr.model == "gemini-2.0-flash");
    REQUIRE(pr.stream);
    REQUIRE(pr.systemPrompt == "sys");
    // System instruction is materialised as a message at index 0.
    REQUIRE(pr.messages.size() == 4);
    REQUIRE(pr.messages[2].role == "assistant");
    REQUIRE(pr.messages[2].toolCalls.size() == 1);
    REQUIRE(pr.messages[2].toolCalls[0].name == "f");
    REQUIRE(pr.messages[3].toolCallId == "f");
}

TEST_CASE("ResponseParser parses Anthropic thinking + cache tokens", "[parser]") {
    std::string body = R"({
        "model":"claude-3-5-sonnet","stop_reason":"tool_use",
        "content":[
            {"type":"thinking","thinking":"let me think","signature":"sig"},
            {"type":"text","text":"result"},
            {"type":"tool_use","id":"tu_1","name":"get_weather","input":{"city":"Paris"}}
        ],
        "usage":{"input_tokens":100,"output_tokens":20,"cache_read_input_tokens":30,"cache_creation_input_tokens":40}
    })";
    auto r = ResponseParser::parse("anthropic", body);
    REQUIRE(r.parsed);
    REQUIRE(r.finishReason == "tool_use");
    REQUIRE(r.assistantText.find("let me think") != std::string::npos);
    REQUIRE(r.assistantText.find("result") != std::string::npos);
    REQUIRE(r.toolCalls.size() == 1);
    REQUIRE(r.toolCalls[0].name == "get_weather");
    REQUIRE(r.usage.cacheTokens == 70);
}

TEST_CASE("ResponseParser parses Gemini multi-candidate, thought tokens", "[parser]") {
    std::string body = R"({
        "candidates":[
            {"content":{"parts":[{"text":"answer"},{"functionCall":{"id":"fc1","name":"f","args":{"a":1}}}]},"finishReason":"STOP"},
            {"content":{"parts":[{"text":"alt"}]},"finishReason":"MAX_TOKENS"}
        ],
        "usageMetadata":{"promptTokenCount":10,"candidatesTokenCount":5,"totalTokenCount":15,"cachedContentTokenCount":3,"thoughtsTokenCount":2}
    })";
    auto r = ResponseParser::parse("gemini", body);
    REQUIRE(r.parsed);
    REQUIRE(r.assistantText == "answer");
    REQUIRE(r.finishReason == "STOP");
    REQUIRE(r.toolCalls.size() == 1);
    REQUIRE(r.toolCalls[0].id == "fc1");
    REQUIRE(r.usage.cacheTokens == 3);
    REQUIRE(r.usage.reasoningTokens == 2);
    // All candidates preserved in raw for the detail view.
    REQUIRE(r.raw["candidates"].size() == 2);
}

TEST_CASE("SSE aggregate handles Anthropic thinking and tool calls", "[parser]") {
    std::string sse =
        "event: message_start\ndata: {\"type\":\"message_start\",\"message\":{\"model\":\"claude\",\"usage\":{\"input_tokens\":5,\"output_tokens\":0}}}\n\n"
        "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"f\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"a\\\":1}\"}}\n\n"
        "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"input_tokens\":5,\"output_tokens\":2}}\n\n";
    auto events = SseParser::parseAll(sse);
    Json agg = SseParser::aggregateAnthropic(events);
    REQUIRE(agg["toolCalls"].size() == 1);
    REQUIRE(agg["toolCalls"][0].value("name", "") == "f");
    REQUIRE(agg.value("finishReason", "") == "tool_use");
    REQUIRE(agg.value("model", "") == "claude");
}

TEST_CASE("ResponseParser parses OpenAI response + usage", "[parser]") {
    std::string body = R"({
        "id":"chatcmpl-1","object":"chat.completion","model":"gpt-4o",
        "choices":[{"index":0,"message":{"role":"assistant","content":"Hi there"},"finish_reason":"stop"}],
        "usage":{"prompt_tokens":9,"completion_tokens":3,"total_tokens":12}
    })";
    auto r = ResponseParser::parse("openai_chat", body);
    REQUIRE(r.parsed);
    REQUIRE(r.assistantText == "Hi there");
    REQUIRE(r.finishReason == "stop");
    REQUIRE(r.usage.present);
    REQUIRE(r.usage.promptTokens == 9);
    REQUIRE(r.usage.completionTokens == 3);
    REQUIRE(r.usage.totalTokens == 12);
}

TEST_CASE("SSE parser handles chunked events", "[parser]") {
    SseParser p;
    std::string part1 = "data: {\"a\":1}\n\n";
    std::string part2 = "data: {\"b\":2}\n\ndata: [DONE]\n\n";
    p.feed(part1.data(), part1.size());
    auto ev1 = p.takeEvents();
    REQUIRE(ev1.size() == 1);
    REQUIRE(ev1[0].data == "{\"a\":1}");

    // feed part2 in two halves to test buffering
    p.feed(part2.data(), 10);
    auto mid = p.takeEvents();
    REQUIRE(mid.empty());
    p.feed(part2.data() + 10, part2.size() - 10);
    auto ev2 = p.takeEvents();
    REQUIRE(ev2.size() == 2);
    REQUIRE(ev2[1].data == "[DONE]");
}

TEST_CASE("SSE aggregate reconstructs OpenAI stream", "[parser]") {
    std::string sse =
        "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\",\"content\":\"Hel\"}}]}\n\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"lo\"}}]}\n\n"
        "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":5,\"completion_tokens\":2,\"total_tokens\":7}}\n\n"
        "data: [DONE]\n\n";
    auto events = SseParser::parseAll(sse);
    REQUIRE(events.size() == 4);
    Json agg = SseParser::aggregateOpenAI(events);
    REQUIRE(agg.value("text", "") == "Hello");
}
