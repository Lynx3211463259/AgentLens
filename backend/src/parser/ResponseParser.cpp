#include "agentlens/parser/RequestParser.h"
#include "agentlens/parser/SseParser.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"

namespace agentlens {

ParsedResponse ResponseParser::parseMcp(const Json& body) {
    ParsedResponse pr;
    pr.protocol = "mcp";
    pr.parsed = true;
    pr.raw = body;
    Json first = body.is_array() && !body.empty() ? body[0] : body;
    if (first.contains("result")) {
        const Json& r = first["result"];
        pr.finishReason = "success";
        if (r.contains("content") && r["content"].is_array()) {
            for (const auto& c : r["content"]) {
                if (c.is_object() && c.value("type", "") == "text") {
                    if (!pr.assistantText.empty()) pr.assistantText += "\n";
                    pr.assistantText += c.value("text", "");
                }
            }
        }
        if (r.contains("tools") && r["tools"].is_array()) {
            for (const auto& t : r["tools"]) {
                ToolCallInfo tc;
                tc.name = t.value("name", "");
                tc.arguments = Json{{"description", t.value("description", "")},
                                    {"inputSchema", t.value("inputSchema", Json::object())}}.dump();
                pr.toolCalls.push_back(tc);
            }
        }
    } else if (first.contains("error")) {
        pr.finishReason = "error";
        pr.assistantText = first["error"].dump();
    }
    return pr;
}

ParsedResponse ResponseParser::parseSseAggregate(const std::string& protocol,
                                                 const std::string& sseText) {
    auto events = SseParser::parseAll(sseText);
    Json agg;
    ParsedResponse pr;
    pr.protocol = protocol;
    pr.parsed = true;
    if (protocol == "anthropic") agg = SseParser::aggregateAnthropic(events);
    else if (protocol == "gemini") agg = SseParser::aggregateGemini(events);
    else agg = SseParser::aggregateOpenAI(events);

    pr.assistantText = agg.value("text", "");
    pr.finishReason = agg.value("finishReason", "");
    pr.model = agg.value("model", "");
    if (agg.contains("toolCalls") && agg["toolCalls"].is_array()) {
        for (const auto& t : agg["toolCalls"]) {
            ToolCallInfo tc;
            tc.id = t.value("id", "");
            tc.name = t.value("name", "");
            tc.arguments = t.value("arguments", "");
            pr.toolCalls.push_back(tc);
        }
    }
    if (agg.contains("usage") && agg["usage"].is_object() && !agg["usage"].empty()) {
        const Json& u = agg["usage"];
        pr.usage.present = true;
        pr.usage.promptTokens = u.value("prompt_tokens", u.value("input_tokens", u.value("promptTokenCount", 0)));
        pr.usage.completionTokens = u.value("completion_tokens", u.value("output_tokens", u.value("candidatesTokenCount", 0)));
        pr.usage.totalTokens = u.value("total_tokens", u.value("totalTokenCount",
                                   pr.usage.promptTokens + pr.usage.completionTokens));
        pr.usage.cacheTokens = u.value("cache_read_input_tokens", 0);
    }
    pr.raw = agg;
    return pr;
}

} // namespace agentlens
