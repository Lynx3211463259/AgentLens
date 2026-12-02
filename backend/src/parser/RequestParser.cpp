#include "agentlens/parser/RequestParser.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"

#include <algorithm>

namespace agentlens {

// ---------------------------------------------------------------------------
// Request parsing
// ---------------------------------------------------------------------------
std::string RequestParser::detectProtocol(const std::string& path, const Json& body,
                                          const std::string& explicitProtocol) {
    if (!explicitProtocol.empty() && explicitProtocol != "auto") return explicitProtocol;
    std::string p = toLower(path);
    Json rpc = body;
    if (body.is_array() && !body.empty()) rpc = body[0];
    if (rpc.is_object() && rpc.value("jsonrpc", "") == "2.0") return "mcp";
    // Anthropic Messages API: /v1/messages (with or without top-level system).
    // Check before the generic OpenAI fallthrough; an "anthropic" path segment
    // or a content-block array in the first message are reliable Anthropic signals.
    if (p.find("/messages") != std::string::npos) {
        bool anthropic = body.contains("system") ||
                         p.find("anthropic") != std::string::npos ||
                         (body.contains("messages") && body["messages"].is_array() &&
                          !body["messages"].empty() && body["messages"][0].is_object() &&
                          body["messages"][0].contains("content") &&
                          body["messages"][0]["content"].is_array());
        if (anthropic) return "anthropic";
    }
    if (p.find("/v1/responses") != std::string::npos || p.find("/responses") != std::string::npos)
        return "openai_responses";
    if (p.find(":streamgeneratecontent") != std::string::npos ||
        p.find(":generatecontent") != std::string::npos ||
        (p.find("/models/") != std::string::npos && body.contains("contents")))
        return "gemini";
    if (body.contains("contents") && !body.contains("messages")) return "gemini";
    return "openai_chat";
}

static std::string extractTextContent(const Json& content, bool& multimodal, std::vector<Json>& blocks) {
    if (content.is_string()) return content.get<std::string>();
    if (content.is_array()) {
        std::string text;
        for (const auto& b : content) {
            blocks.push_back(b);
            if (b.is_object()) {
                std::string t = b.value("type", "");
                if (t == "text" && b.contains("text")) {
                    text += b["text"].get<std::string>();
                } else if (t == "image_url" || t == "image" || t == "input_image" ||
                           t == "audio" || t == "input_audio" || t == "video") {
                    multimodal = true;
                }
            }
        }
        return text;
    }
    if (content.is_object()) {
        blocks.push_back(content);
        if (content.contains("text")) return content["text"].get<std::string>();
    }
    return "";
}

ParsedRequest RequestParser::parseOpenAI(const Json& body) {
    ParsedRequest pr;
    pr.protocol = "openai_chat";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    pr.stream = body.value("stream", false);

    if (body.contains("messages") && body["messages"].is_array()) {
        for (const auto& m : body["messages"]) {
            MessageInfo mi;
            mi.role = m.value("role", "");
            if (m.contains("content")) {
                bool mm = false;
                mi.content = extractTextContent(m["content"], mm, mi.contentBlocks);
                if (mm) pr.hasMultimodal = true;
            }
            mi.length = mi.content.size();
            if (m.contains("tool_calls") && m["tool_calls"].is_array()) {
                for (const auto& tc : m["tool_calls"]) {
                    ToolCallInfo tci;
                    tci.id = tc.value("id", "");
                    if (tc.contains("function")) {
                        tci.name = tc["function"].value("name", "");
                        const Json& args = tc["function"].value("arguments", Json(""));
                        tci.arguments = args.is_string() ? args.get<std::string>() : args.dump();
                    }
                    mi.toolCalls.push_back(tci);
                }
            }
            if (m.contains("tool_call_id")) mi.toolCallId = m["tool_call_id"].get<std::string>();
            if (m.contains("name")) mi.name = m["name"].get<std::string>();
            if (mi.role == "system" || mi.role == "developer") {
                if (!pr.systemPrompt.empty()) pr.systemPrompt += "\n\n";
                pr.systemPrompt += mi.content;
            }
            pr.messages.push_back(std::move(mi));
        }
    }
    if (body.contains("tools") && body["tools"].is_array()) {
        for (const auto& t : body["tools"]) {
            ToolDefinition td;
            if (t.contains("function")) {
                td.name = t["function"].value("name", "");
                td.description = t["function"].value("description", "");
                if (t["function"].contains("parameters")) td.schema = t["function"]["parameters"];
            } else {
                td.name = t.value("name", "");
                td.description = t.value("description", "");
                if (t.contains("input_schema")) td.schema = t["input_schema"];
            }
            pr.tools.push_back(td);
        }
    }
    static const char* paramKeys[] = {"temperature", "top_p", "max_tokens", "max_completion_tokens",
                                      "stop", "frequency_penalty", "presence_penalty", "seed",
                                      "tool_choice", "parallel_tool_calls", "response_format",
                                      "reasoning_effort", "n", "logprobs"};
    for (const char* k : paramKeys) {
        if (body.contains(k)) pr.parameters[k] = body[k];
    }
    for (auto it = body.begin(); it != body.end(); ++it) {
        pr.estimatedPromptChars += it.value().is_string() ? it.value().get<std::string>().size() : 0;
    }
    return pr;
}

ParsedRequest RequestParser::parseAnthropic(const Json& body) {
    ParsedRequest pr;
    pr.protocol = "anthropic";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    pr.stream = body.value("stream", false);
    if (body.contains("system")) {
        if (body["system"].is_string()) pr.systemPrompt = body["system"].get<std::string>();
        else if (body["system"].is_array()) {
            for (const auto& b : body["system"]) {
                if (b.is_object() && b.value("type", "") == "text")
                    pr.systemPrompt += b.value("text", "");
            }
        }
        MessageInfo sys; sys.role = "system"; sys.content = pr.systemPrompt; sys.length = sys.content.size();
        pr.messages.push_back(sys);
    }
    if (body.contains("messages") && body["messages"].is_array()) {
        for (const auto& m : body["messages"]) {
            MessageInfo mi;
            mi.role = m.value("role", "");
            if (m.contains("content")) {
                bool mm = false;
                mi.content = extractTextContent(m["content"], mm, mi.contentBlocks);
                if (mm) pr.hasMultimodal = true;
                // Anthropic tool_use / tool_result blocks
                if (m["content"].is_array()) {
                    for (const auto& b : m["content"]) {
                        if (!b.is_object()) continue;
                        std::string t = b.value("type", "");
                        if (t == "tool_use") {
                            ToolCallInfo tc;
                            tc.id = b.value("id", "");
                            tc.name = b.value("name", "");
                            tc.arguments = b.contains("input") ? b["input"].dump() : "{}";
                            mi.toolCalls.push_back(tc);
                        } else if (t == "tool_result") {
                            mi.toolCallId = b.value("tool_use_id", "");
                            // Some providers wrap the tool payload in a content array.
                            if (b.contains("content")) {
                                bool mm = false;
                                std::vector<Json> blocks;
                                mi.content = extractTextContent(b["content"], mm, blocks);
                            }
                        }
                    }
                }
            }
            mi.length = mi.content.size();
            pr.messages.push_back(std::move(mi));
        }
    }
    if (body.contains("tools") && body["tools"].is_array()) {
        for (const auto& t : body["tools"]) {
            ToolDefinition td;
            td.name = t.value("name", "");
            td.description = t.value("description", "");
            if (t.contains("input_schema")) td.schema = t["input_schema"];
            pr.tools.push_back(td);
        }
    }
    static const char* paramKeys[] = {"temperature", "top_p", "top_k", "max_tokens",
                                      "stop_sequences", "tool_choice", "thinking"};
    for (const char* k : paramKeys) {
        if (body.contains(k)) pr.parameters[k] = body[k];
    }
    return pr;
}

ParsedRequest RequestParser::parseGemini(const std::string& path, const Json& body) {
    ParsedRequest pr;
    pr.protocol = "gemini";
    pr.parsed = true;
    pr.raw = body;
    // Gemini identifies the model in the URL (models/<name>:generateContent).
    // Extract it when present; generationConfig.model is a non-standard fallback.
    std::string lower = toLower(path);
    auto pos = lower.find("/models/");
    if (pos != std::string::npos) {
        size_t start = pos + 8;
        size_t end = lower.find(':', start);
        if (end == std::string::npos) end = lower.find('/', start);
        if (end != std::string::npos && end > start) pr.model = path.substr(start, end - start);
    }
    if (pr.model.empty() && body.contains("generationConfig") && body["generationConfig"].contains("model"))
        pr.model = body["generationConfig"]["model"].get<std::string>();
    // Streaming uses the :streamGenerateContent method.
    pr.stream = lower.find(":streamgeneratecontent") != std::string::npos ||
                (body.contains("generationConfig") &&
                 body["generationConfig"].value("stream", false));
    if (body.contains("contents") && body["contents"].is_array()) {
        for (const auto& c : body["contents"]) {
            MessageInfo mi;
            mi.role = c.value("role", "user");
            if (mi.role == "model") mi.role = "assistant";
            if (c.contains("parts") && c["parts"].is_array()) {
                for (const auto& p : c["parts"]) {
                    mi.contentBlocks.push_back(p);
                    if (p.contains("text")) mi.content += p["text"].get<std::string>();
                    else if (p.contains("inlineData") || p.contains("fileData")) pr.hasMultimodal = true;
                    else if (p.contains("functionCall")) {
                        ToolCallInfo tc;
                        tc.name = p["functionCall"].value("name", "");
                        tc.arguments = p["functionCall"].contains("args") ? p["functionCall"]["args"].dump() : "{}";
                        mi.toolCalls.push_back(tc);
                    } else if (p.contains("functionResponse")) {
                        // Gemini tool results: track the call id for the tool view.
                        mi.toolCallId = p["functionResponse"].value("name", "");
                        mi.content += p["functionResponse"].value("response", Json::object()).dump();
                    } else if (p.value("thought", false)) {
                        // Thinking/reasoning blocks contribute to text but are marked
                        // via the raw part (kept in contentBlocks).
                        if (p.contains("text")) mi.content += p["text"].get<std::string>();
                    }
                }
            }
            mi.length = mi.content.size();
            pr.messages.push_back(std::move(mi));
        }
    }
    if (body.contains("systemInstruction") && body["systemInstruction"].contains("parts")) {
        for (const auto& p : body["systemInstruction"]["parts"]) {
            if (p.contains("text")) pr.systemPrompt += p["text"].get<std::string>();
        }
        if (!pr.systemPrompt.empty()) {
            MessageInfo sys; sys.role = "system"; sys.content = pr.systemPrompt;
            sys.length = sys.content.size();
            pr.messages.insert(pr.messages.begin(), sys);
        }
    }
    if (body.contains("tools") && body["tools"].is_array()) {
        for (const auto& t : body["tools"]) {
            if (t.contains("functionDeclarations")) {
                for (const auto& fd : t["functionDeclarations"]) {
                    ToolDefinition td;
                    td.name = fd.value("name", "");
                    td.description = fd.value("description", "");
                    if (fd.contains("parameters")) td.schema = fd["parameters"];
                    pr.tools.push_back(td);
                }
            }
        }
    }
    if (body.contains("generationConfig")) {
        const Json& gc = body["generationConfig"];
        static const char* keys[] = {"temperature", "topP", "topK", "maxOutputTokens",
                                     "stopSequences", "candidateCount", "responseMimeType"};
        for (const char* k : keys) if (gc.contains(k)) pr.parameters[k] = gc[k];
    }
    return pr;
}

ParsedRequest RequestParser::parseOpenAIResponses(const Json& body) {
    ParsedRequest pr;
    pr.protocol = "openai_responses";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    pr.stream = body.value("stream", false);
    if (body.contains("instructions") && body["instructions"].is_string()) {
        pr.systemPrompt = body["instructions"].get<std::string>();
        MessageInfo sys; sys.role = "system"; sys.content = pr.systemPrompt; sys.length = sys.content.size();
        pr.messages.push_back(sys);
    }
    if (body.contains("input")) {
        const Json& input = body["input"];
        if (input.is_string()) {
            MessageInfo mi; mi.role = "user"; mi.content = input.get<std::string>();
            mi.length = mi.content.size();
            pr.messages.push_back(mi);
        } else if (input.is_array()) {
            for (const auto& item : input) {
                MessageInfo mi;
                mi.role = item.value("role", "user");
                if (item.contains("content")) {
                    bool mm = false;
                    mi.content = extractTextContent(item["content"], mm, mi.contentBlocks);
                    if (mm) pr.hasMultimodal = true;
                }
                mi.length = mi.content.size();
                pr.messages.push_back(std::move(mi));
            }
        }
    }
    if (body.contains("tools") && body["tools"].is_array()) {
        for (const auto& t : body["tools"]) {
            ToolDefinition td;
            td.name = t.value("name", "");
            td.description = t.value("description", "");
            if (t.contains("parameters")) td.schema = t["parameters"];
            pr.tools.push_back(td);
        }
    }
    static const char* keys[] = {"temperature", "top_p", "max_output_tokens", "tool_choice",
                                 "parallel_tool_calls", "reasoning", "text"};
    for (const char* k : keys) if (body.contains(k)) pr.parameters[k] = body[k];
    return pr;
}

ParsedRequest RequestParser::parseMcp(const Json& body) {
    ParsedRequest pr;
    pr.protocol = "mcp";
    pr.parsed = true;
    pr.raw = body;
    pr.stream = false;
    std::vector<Json> frames;
    if (body.is_array()) frames = body.get<std::vector<Json>>();
    else frames.push_back(body);
    for (const auto& f : frames) {
        if (!f.is_object()) continue;
        std::string method = f.value("method", "");
        if (method.rfind("notifications/", 0) == 0) pr.stream = true;
        std::string id = f.contains("id") ? f["id"].dump() : "";
        Json params = f.contains("params") && f["params"].is_object() ? f["params"] : Json::object();
        MessageInfo msg;
        if (method == "tools/call") {
            msg.role = "assistant";
            msg.name = params.value("name", "");
            std::string args = params.contains("arguments") ? params["arguments"].dump() : "{}";
            msg.toolCalls.push_back({id, msg.name, args});
            msg.content = "tools/call " + msg.name;
        } else if (method.rfind("notifications/", 0) == 0) {
            msg.role = "system";
            msg.content = method;
        } else {
            msg.role = "user";
            msg.content = method;
        }
        msg.length = msg.content.size();
        pr.messages.push_back(msg);
        if (method == "tools/list" && params.contains("tools") && params["tools"].is_array()) {
            for (const auto& t : params["tools"]) {
                ToolDefinition td;
                td.name = t.value("name", "");
                td.description = t.value("description", "");
                if (t.contains("inputSchema")) td.schema = t["inputSchema"];
                pr.tools.push_back(td);
            }
        }
    }
    return pr;
}

ParsedRequest RequestParser::parse(const std::string& path, const std::string& bodyText,
                                   const std::string& explicitProtocol) {
    Json body;
    if (!tryParseJson(bodyText, body)) {
        ParsedRequest pr;
        pr.parsed = false;
        pr.parseError = "Request body is not valid JSON";
        pr.protocol = detectProtocol(path, Json::object(), explicitProtocol);
        return pr;
    }
    std::string proto = detectProtocol(path, body, explicitProtocol);
    if (proto == "mcp") return parseMcp(body);
    if (proto == "anthropic") return parseAnthropic(body);
    if (proto == "gemini") return parseGemini(path, body);
    if (proto == "openai_responses") return parseOpenAIResponses(body);
    return parseOpenAI(body);
}

// ---------------------------------------------------------------------------
// Response parsing
// ---------------------------------------------------------------------------
ParsedResponse ResponseParser::parseOpenAI(const Json& body) {
    ParsedResponse pr;
    pr.protocol = "openai_chat";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    if (body.contains("choices") && body["choices"].is_array() && !body["choices"].empty()) {
        const Json& c0 = body["choices"][0];
        if (c0.contains("message")) {
            const Json& msg = c0["message"];
            if (msg.contains("content")) {
                const Json& ct = msg["content"];
                pr.assistantText = ct.is_string() ? ct.get<std::string>() : ct.dump();
            }
            if (msg.contains("tool_calls") && msg["tool_calls"].is_array()) {
                for (const auto& tc : msg["tool_calls"]) {
                    ToolCallInfo tci;
                    tci.id = tc.value("id", "");
                    if (tc.contains("function")) {
                        tci.name = tc["function"].value("name", "");
                        const Json& a = tc["function"].value("arguments", Json(""));
                        tci.arguments = a.is_string() ? a.get<std::string>() : a.dump();
                    }
                    pr.toolCalls.push_back(tci);
                }
            }
        }
        pr.finishReason = c0.value("finish_reason", "");
    }
    if (body.contains("usage") && body["usage"].is_object()) {
        const Json& u = body["usage"];
        pr.usage.present = true;
        pr.usage.promptTokens = u.value("prompt_tokens", 0);
        pr.usage.completionTokens = u.value("completion_tokens", 0);
        pr.usage.totalTokens = u.value("total_tokens", pr.usage.promptTokens + pr.usage.completionTokens);
        if (u.contains("prompt_tokens_details") && u["prompt_tokens_details"].contains("cached_tokens"))
            pr.usage.cacheTokens = u["prompt_tokens_details"].value("cached_tokens", 0);
        if (u.contains("completion_tokens_details") && u["completion_tokens_details"].contains("reasoning_tokens"))
            pr.usage.reasoningTokens = u["completion_tokens_details"].value("reasoning_tokens", 0);
    }
    return pr;
}

ParsedResponse ResponseParser::parseAnthropic(const Json& body) {
    ParsedResponse pr;
    pr.protocol = "anthropic";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    if (body.contains("content") && body["content"].is_array()) {
        for (const auto& b : body["content"]) {
            if (!b.is_object()) continue;
            std::string t = b.value("type", "");
            if (t == "text") pr.assistantText += b.value("text", "");
            else if (t == "thinking") {
                // Extended thinking: expose as text so analytics/search see it.
                // The raw block (with signature) stays in `raw`.
                pr.assistantText += b.value("thinking", "");
            } else if (t == "tool_use") {
                ToolCallInfo tc;
                tc.id = b.value("id", "");
                tc.name = b.value("name", "");
                tc.arguments = b.contains("input") ? b["input"].dump() : "{}";
                pr.toolCalls.push_back(tc);
            }
        }
    }
    pr.finishReason = body.value("stop_reason", "");
    if (body.contains("usage") && body["usage"].is_object()) {
        const Json& u = body["usage"];
        pr.usage.present = true;
        pr.usage.promptTokens = u.value("input_tokens", 0);
        pr.usage.completionTokens = u.value("output_tokens", 0);
        pr.usage.totalTokens = pr.usage.promptTokens + pr.usage.completionTokens;
        pr.usage.cacheTokens = u.value("cache_read_input_tokens", 0) +
                               u.value("cache_creation_input_tokens", 0);
    }
    return pr;
}

ParsedResponse ResponseParser::parseGemini(const Json& body) {
    ParsedResponse pr;
    pr.protocol = "gemini";
    pr.parsed = true;
    pr.raw = body;
    if (body.contains("candidates") && body["candidates"].is_array() && !body["candidates"].empty()) {
        // Primary candidate drives normalized text/tool calls; all candidates
        // remain available in `raw` for the detail view.
        const Json& c0 = body["candidates"][0];
        if (c0.contains("content") && c0["content"].contains("parts")) {
            for (const auto& p : c0["content"]["parts"]) {
                if (p.contains("text")) pr.assistantText += p["text"].get<std::string>();
                else if (p.contains("functionCall")) {
                    ToolCallInfo tc;
                    tc.id = p["functionCall"].value("id", "");
                    tc.name = p["functionCall"].value("name", "");
                    tc.arguments = p["functionCall"].contains("args") ? p["functionCall"]["args"].dump() : "{}";
                    pr.toolCalls.push_back(tc);
                }
            }
        }
        pr.finishReason = c0.value("finishReason", "");
    }
    if (body.contains("usageMetadata") && body["usageMetadata"].is_object()) {
        const Json& u = body["usageMetadata"];
        pr.usage.present = true;
        pr.usage.promptTokens = u.value("promptTokenCount", 0);
        pr.usage.completionTokens = u.value("candidatesTokenCount", 0);
        pr.usage.totalTokens = u.value("totalTokenCount", pr.usage.promptTokens + pr.usage.completionTokens);
        pr.usage.cacheTokens = u.value("cachedContentTokenCount", 0);
        pr.usage.reasoningTokens = u.value("thoughtsTokenCount", 0);
    }
    return pr;
}

ParsedResponse ResponseParser::parseOpenAIResponses(const Json& body) {
    ParsedResponse pr;
    pr.protocol = "openai_responses";
    pr.parsed = true;
    pr.raw = body;
    pr.model = body.value("model", "");
    if (body.contains("output") && body["output"].is_array()) {
        for (const auto& item : body["output"]) {
            if (!item.is_object()) continue;
            std::string t = item.value("type", "");
            if (t == "message" && item.contains("content")) {
                for (const auto& c : item["content"]) {
                    if (c.value("type", "") == "output_text") pr.assistantText += c.value("text", "");
                }
            } else if (t == "function_call") {
                ToolCallInfo tc;
                tc.id = item.value("call_id", "");
                tc.name = item.value("name", "");
                tc.arguments = item.value("arguments", "{}");
                pr.toolCalls.push_back(tc);
            }
        }
    }
    if (body.contains("usage") && body["usage"].is_object()) {
        const Json& u = body["usage"];
        pr.usage.present = true;
        pr.usage.promptTokens = u.value("input_tokens", 0);
        pr.usage.completionTokens = u.value("output_tokens", 0);
        pr.usage.totalTokens = u.value("total_tokens", pr.usage.promptTokens + pr.usage.completionTokens);
    }
    return pr;
}

ParsedResponse ResponseParser::parse(const std::string& protocol, const std::string& bodyText) {
    Json body;
    if (!tryParseJson(bodyText, body)) {
        ParsedResponse pr;
        pr.parsed = false;
        pr.parseError = "Response body is not valid JSON";
        pr.protocol = protocol;
        return pr;
    }
    if (protocol == "mcp") return parseMcp(body);
    if (protocol == "anthropic") return parseAnthropic(body);
    if (protocol == "gemini") return parseGemini(body);
    if (protocol == "openai_responses") return parseOpenAIResponses(body);
    return parseOpenAI(body);
}

} // namespace agentlens
