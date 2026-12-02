#include "agentlens/provider/ProtocolTransform.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/Uuid.h"

#include <map>
#include <sstream>

namespace agentlens {

namespace {

// Extract plain text from an Anthropic-style content value: either a string or
// an array of blocks where text blocks contribute their `text` field.
std::string extractText(const Json& content) {
    if (content.is_string()) return content.get<std::string>();
    std::string out;
    if (content.is_array()) {
        for (const auto& blk : content) {
            if (blk.is_string()) { out += blk.get<std::string>(); continue; }
            if (!blk.is_object()) continue;
            std::string t = blk.value("type", "");
            if (t == "text" || t.empty()) out += blk.value("text", "");
        }
    }
    return out;
}

Json anthropicToOpenAIChat(const Json& req, bool stream) {
    Json out = Json::object();
    out["model"] = req.value("model", "");
    Json msgs = Json::array();

    if (req.contains("system")) {
        std::string sys = extractText(req["system"]);
        if (!sys.empty()) msgs.push_back({{"role", "system"}, {"content", sys}});
    }

    if (req.contains("messages") && req["messages"].is_array()) {
        for (const auto& m : req["messages"]) {
            std::string role = m.value("role", "user");
            Json content = m.contains("content") ? m["content"] : Json();
            if (content.is_string()) {
                msgs.push_back({{"role", role}, {"content", content}});
                continue;
            }
            if (!content.is_array()) continue;

            if (role == "assistant") {
                Json toolCalls = Json::array();
                for (const auto& blk : content) {
                    if (blk.value("type", "") == "tool_use") {
                        toolCalls.push_back({{"id", blk.value("id", "")},
                                             {"type", "function"},
                                             {"function", {{"name", blk.value("name", "")},
                                                           {"arguments", blk.contains("input") ? blk["input"].dump() : "{}"}}}});
                    }
                }
                Json am = {{"role", "assistant"}};
                std::string text = extractText(content);
                am["content"] = text.empty() ? Json(nullptr) : Json(text);
                if (!toolCalls.empty()) am["tool_calls"] = toolCalls;
                msgs.push_back(am);
            } else {
                // User turn: tool_result blocks become role=tool messages, the
                // remaining blocks become a user message (text or multimodal).
                for (const auto& blk : content) {
                    if (blk.value("type", "") == "tool_result") {
                        std::string ctext = extractText(blk.value("content", Json()));
                        msgs.push_back({{"role", "tool"},
                                        {"tool_call_id", blk.value("tool_use_id", "")},
                                        {"content", ctext}});
                    }
                }
                Json parts = Json::array();
                for (const auto& blk : content) {
                    std::string t = blk.value("type", "");
                    if (t == "text") parts.push_back({{"type", "text"}, {"text", blk.value("text", "")}});
                    else if (t == "image") {
                        Json src = blk.value("source", Json::object());
                        std::string data = src.value("data", "");
                        if (!data.empty()) {
                            std::string url = "data:" + src.value("media_type", "image/png") + ";base64," + data;
                            parts.push_back({{"type", "image_url"}, {"image_url", {{"url", url}}}});
                        }
                    }
                }
                if (!parts.empty()) {
                    if (parts.size() == 1 && parts[0].value("type", "") == "text")
                        msgs.push_back({{"role", "user"}, {"content", parts[0]["text"]}});
                    else
                        msgs.push_back({{"role", "user"}, {"content", parts}});
                }
            }
        }
    }
    out["messages"] = msgs;
    if (req.contains("max_tokens")) out["max_tokens"] = req["max_tokens"];
    if (req.contains("temperature")) out["temperature"] = req["temperature"];
    if (req.contains("top_p")) out["top_p"] = req["top_p"];
    if (req.contains("stop_sequences")) out["stop"] = req["stop_sequences"];

    if (req.contains("tools") && req["tools"].is_array()) {
        Json tools = Json::array();
        for (const auto& t : req["tools"]) {
            Json params = t.contains("input_schema") ? t["input_schema"]
                                                      : Json{{"type", "object"}, {"properties", Json::object()}};
            tools.push_back({{"type", "function"},
                             {"function", {{"name", t.value("name", "")},
                                           {"description", t.value("description", "")},
                                           {"parameters", params}}}});
        }
        out["tools"] = tools;
        if (req.contains("tool_choice")) {
            const Json& tc = req["tool_choice"];
            std::string type = tc.value("type", "auto");
            if (type == "auto") out["tool_choice"] = "auto";
            else if (type == "any") out["tool_choice"] = "required";
            else if (type == "tool" && tc.contains("name"))
                out["tool_choice"] = {{"type", "function"}, {"function", {{"name", tc.value("name", "")}}}};
        }
    }
    out["stream"] = stream;
    if (stream) out["stream_options"] = {{"include_usage", true}};
    return out;
}

Json anthropicToOpenAIResponses(const Json& req, bool stream) {
    Json out = Json::object();
    out["model"] = req.value("model", "");
    if (req.contains("system")) {
        std::string sys = extractText(req["system"]);
        if (!sys.empty()) out["instructions"] = sys;
    }
    Json input = Json::array();
    if (req.contains("messages") && req["messages"].is_array()) {
        for (const auto& m : req["messages"]) {
            std::string role = m.value("role", "user");
            Json content = m.contains("content") ? m["content"] : Json();
            if (content.is_string()) {
                input.push_back({{"role", role}, {"content", content}});
                continue;
            }
            if (!content.is_array()) continue;
            for (const auto& blk : content) {
                std::string t = blk.value("type", "");
                if (t == "text") {
                    input.push_back({{"role", role},
                                     {"content", Json::array({{{"type", role == "assistant" ? "output_text" : "input_text"},
                                                               {"text", blk.value("text", "")}}})}});
                } else if (t == "tool_use") {
                    input.push_back({{"type", "function_call"},
                                     {"call_id", blk.value("id", "")},
                                     {"name", blk.value("name", "")},
                                     {"arguments", blk.contains("input") ? blk["input"].dump() : "{}"}});
                } else if (t == "tool_result") {
                    input.push_back({{"type", "function_call_output"},
                                     {"call_id", blk.value("tool_use_id", "")},
                                     {"output", extractText(blk.value("content", Json()))}});
                } else if (t == "image") {
                    Json src = blk.value("source", Json::object());
                    input.push_back({{"role", role},
                                     {"content", Json::array({{{"type", "input_image"},
                                                               {"image_url", "data:" + src.value("media_type", "image/png") +
                                                                             ";base64," + src.value("data", "")}}})}});
                }
            }
        }
    }
    out["input"] = input;
    if (req.contains("max_tokens")) out["max_output_tokens"] = req["max_tokens"];
    if (req.contains("temperature")) out["temperature"] = req["temperature"];
    if (req.contains("top_p")) out["top_p"] = req["top_p"];
    if (req.contains("tools") && req["tools"].is_array()) {
        Json tools = Json::array();
        for (const auto& t : req["tools"]) {
            Json params = t.contains("input_schema") ? t["input_schema"]
                                                      : Json{{"type", "object"}, {"properties", Json::object()}};
            tools.push_back({{"type", "function"},
                             {"name", t.value("name", "")},
                             {"description", t.value("description", "")},
                             {"parameters", params}});
        }
        out["tools"] = tools;
    }
    out["stream"] = stream;
    return out;
}

Json anthropicToGemini(const Json& req, bool stream) {
    Json out = Json::object();
    if (req.contains("system")) {
        std::string sys = extractText(req["system"]);
        if (!sys.empty()) out["systemInstruction"] = {{"parts", Json::array({{{"text", sys}}})}};
    }
    Json contents = Json::array();
    if (req.contains("messages") && req["messages"].is_array()) {
        for (const auto& m : req["messages"]) {
            std::string role = m.value("role", "user");
            std::string grole = role == "assistant" ? "model" : "user";
            Json parts = Json::array();
            Json content = m.contains("content") ? m["content"] : Json();
            if (content.is_string()) {
                parts.push_back({{"text", content}});
            } else if (content.is_array()) {
                for (const auto& blk : content) {
                    std::string t = blk.value("type", "");
                    if (t == "text") parts.push_back({{"text", blk.value("text", "")}});
                    else if (t == "image") {
                        Json src = blk.value("source", Json::object());
                        parts.push_back({{"inlineData", {{"mimeType", src.value("media_type", "image/png")},
                                                         {"data", src.value("data", "")}}}});
                    } else if (t == "tool_use") {
                        parts.push_back({{"functionCall", {{"name", blk.value("name", "")},
                                                           {"args", blk.contains("input") ? blk["input"] : Json::object()}}}});
                    } else if (t == "tool_result") {
                        std::string ctext = extractText(blk.value("content", Json()));
                        parts.push_back({{"functionResponse", {{"name", blk.value("tool_use_id", "")},
                                                               {"response", {{"content", ctext}}}}}});
                    }
                }
            }
            if (!parts.empty()) contents.push_back({{"role", grole}, {"parts", parts}});
        }
    }
    out["contents"] = contents;
    Json gen = Json::object();
    if (req.contains("max_tokens")) gen["maxOutputTokens"] = req["max_tokens"];
    if (req.contains("temperature")) gen["temperature"] = req["temperature"];
    if (req.contains("top_p")) gen["topP"] = req["top_p"];
    if (req.contains("stop_sequences")) gen["stopSequences"] = req["stop_sequences"];
    if (!gen.empty()) out["generationConfig"] = gen;
    if (req.contains("tools") && req["tools"].is_array()) {
        Json decls = Json::array();
        for (const auto& t : req["tools"]) {
            Json params = t.contains("input_schema") ? t["input_schema"]
                                                      : Json{{"type", "object"}, {"properties", Json::object()}};
            decls.push_back({{"name", t.value("name", "")},
                             {"description", t.value("description", "")},
                             {"parameters", params}});
        }
        out["tools"] = Json::array({{{"functionDeclarations", decls}}});
    }
    return out;
}

Json anthropicToBedrock(const Json& req, bool stream) {
    Json out = Json::object();
    Json messages = Json::array();
    Json system = Json::array();
    if (req.contains("system")) {
        std::string s = extractText(req["system"]);
        if (!s.empty()) system.push_back({{"text", s}});
    }
    if (req.contains("messages") && req["messages"].is_array()) {
        for (const auto& m : req["messages"]) {
            std::string role = m.value("role", "user");
            std::string brole = role == "assistant" ? "assistant" : "user";
            Json content = Json::array();
            Json c = m.contains("content") ? m["content"] : Json();
            if (c.is_string()) content.push_back({{"text", c}});
            else if (c.is_array()) {
                for (const auto& blk : c) {
                    std::string t = blk.value("type", "");
                    if (t == "text") content.push_back({{"text", blk.value("text", "")}});
                    else if (t == "image") {
                        Json src = blk.value("source", Json::object());
                        std::string mt = src.value("media_type", "image/png");
                        std::string fmt = mt.find("png") != std::string::npos ? "png" : "jpeg";
                        content.push_back({{"image", {{"format", fmt},
                                                      {"source", {{"bytes", base64Decode(src.value("data", ""))}}}}}});
                    } else if (t == "tool_use") {
                        content.push_back({{"toolUse", {{"toolUseId", blk.value("id", "")},
                                                        {"name", blk.value("name", "")},
                                                        {"input", blk.contains("input") ? blk["input"] : Json::object()}}}});
                    } else if (t == "tool_result") {
                        content.push_back({{"toolResult", {{"toolUseId", blk.value("tool_use_id", "")},
                                                           {"content", Json::array({{{"text", extractText(blk.value("content", Json()))}}})}}}});
                    }
                }
            }
            messages.push_back({{"role", brole}, {"content", content}});
        }
    }
    out["messages"] = messages;
    if (!system.empty()) out["system"] = system;
    Json inf = Json::object();
    if (req.contains("max_tokens")) inf["maxTokens"] = req["max_tokens"];
    if (req.contains("temperature")) inf["temperature"] = req["temperature"];
    if (req.contains("top_p")) inf["topP"] = req["top_p"];
    if (req.contains("stop_sequences")) inf["stopSequences"] = req["stop_sequences"];
    if (!inf.empty()) out["inferenceConfig"] = inf;
    if (req.contains("tools") && req["tools"].is_array()) {
        Json tools = Json::array();
        for (const auto& t : req["tools"]) {
            Json params = t.contains("input_schema") ? t["input_schema"]
                                                      : Json{{"type", "object"}, {"properties", Json::object()}};
            tools.push_back({{"toolSpec", {{"name", t.value("name", "")},
                                           {"description", t.value("description", "")},
                                           {"inputSchema", {{"json", params}}}}}});
        }
        out["toolConfig"] = Json{{"tools", tools}};
    }
    return out;
}

Json openAIChatToAnthropic(const Json& r) {
    Json content = Json::array();
    std::string text;
    Json toolCalls = Json::array();
    std::string stopReason = "end_turn";
    if (r.contains("choices") && r["choices"].is_array() && !r["choices"].empty()) {
        const Json& c = r["choices"][0];
        Json msg = c.contains("message") ? c["message"] : Json::object();
        if (msg.contains("content") && msg["content"].is_string()) text = msg["content"].get<std::string>();
        else if (msg.contains("content") && msg["content"].is_array()) {
            for (const auto& p : msg["content"]) if (p.value("type", "") == "text") text += p.value("text", "");
        }
        if (msg.contains("tool_calls") && msg["tool_calls"].is_array()) toolCalls = msg["tool_calls"];
        std::string fr = c.value("finish_reason", "");
        if (fr == "tool_calls") stopReason = "tool_use";
        else if (fr == "length") stopReason = "max_tokens";
        else if (fr == "stop") stopReason = "end_turn";
        else if (!fr.empty()) stopReason = fr;
    }
    if (!text.empty()) content.push_back({{"type", "text"}, {"text", text}});
    for (const auto& tc : toolCalls) {
        Json fn = tc.value("function", Json::object());
        Json input = Json::object();
        try { input = Json::parse(fn.value("arguments", "{}")); } catch (...) { input = Json::object(); }
        content.push_back({{"type", "tool_use"}, {"id", tc.value("id", "")},
                           {"name", fn.value("name", "")}, {"input", input}});
    }
    Json usage = r.value("usage", Json::object());
    Json out = {{"id", r.value("id", generateId("msg"))},
                {"type", "message"}, {"role", "assistant"},
                {"model", r.value("model", "")},
                {"content", content}, {"stop_reason", stopReason},
                {"usage", {{"input_tokens", usage.value("prompt_tokens", 0)},
                           {"output_tokens", usage.value("completion_tokens", 0)}}}};
    return out;
}

Json geminiToAnthropic(const Json& r) {
    Json content = Json::array();
    std::string text;
    std::string stopReason = "end_turn";
    if (r.contains("candidates") && r["candidates"].is_array() && !r["candidates"].empty()) {
        const Json& c = r["candidates"][0];
        if (c.contains("content") && c["content"].contains("parts")) {
            for (const auto& p : c["content"]["parts"]) {
                if (p.contains("text")) text += p.value("text", "");
                else if (p.contains("functionCall")) {
                    const Json& fc = p["functionCall"];
                    content.push_back({{"type", "tool_use"},
                                       {"id", fc.value("id", generateId("toolu"))},
                                       {"name", fc.value("name", "")},
                                       {"input", fc.contains("args") ? fc["args"] : Json::object()}});
                }
            }
        }
        std::string fr = c.value("finishReason", "");
        if (fr == "MAX_TOKENS") stopReason = "max_tokens";
        else if (fr == "STOP") stopReason = "end_turn";
    }
    if (!text.empty()) content.insert(content.begin(), Json{{"type", "text"}, {"text", text}});
    Json usage = r.value("usageMetadata", Json::object());
    Json out = {{"id", generateId("msg")}, {"type", "message"}, {"role", "assistant"},
                {"model", r.value("modelVersion", "")}, {"content", content},
                {"stop_reason", stopReason},
                {"usage", {{"input_tokens", usage.value("promptTokenCount", 0)},
                           {"output_tokens", usage.value("candidatesTokenCount", 0)}}}};
    return out;
}

Json openAIResponsesToAnthropic(const Json& r) {
    Json content = Json::array();
    std::string text;
    if (r.contains("output") && r["output"].is_array()) {
        for (const auto& item : r["output"]) {
            std::string type = item.value("type", "");
            if (type == "message" && item.contains("content") && item["content"].is_array()) {
                for (const auto& c : item["content"])
                    if (c.value("type", "") == "output_text") text += c.value("text", "");
            } else if (type == "function_call") {
                Json input = Json::object();
                try { input = Json::parse(item.value("arguments", "{}")); } catch (...) { input = Json::object(); }
                content.push_back({{"type", "tool_use"},
                                   {"id", item.value("call_id", item.value("id", ""))},
                                   {"name", item.value("name", "")}, {"input", input}});
            }
        }
    }
    if (!text.empty()) content.insert(content.begin(), Json{{"type", "text"}, {"text", text}});
    Json usage = r.value("usage", Json::object());
    return Json{{"id", r.value("id", generateId("msg"))}, {"type", "message"}, {"role", "assistant"},
                {"model", r.value("model", "")}, {"content", content}, {"stop_reason", "end_turn"},
                {"usage", {{"input_tokens", usage.value("input_tokens", 0)},
                           {"output_tokens", usage.value("output_tokens", 0)}}}};
}

Json bedrockToAnthropic(const Json& r) {
    Json content = Json::array();
    std::string text;
    std::string stopReason = "end_turn";
    if (r.contains("output") && r["output"].contains("message") &&
        r["output"]["message"].contains("content")) {
        for (const auto& blk : r["output"]["message"]["content"]) {
            if (blk.contains("text")) text += blk.value("text", "");
            else if (blk.contains("toolUse")) {
                const Json& tu = blk["toolUse"];
                content.push_back({{"type", "tool_use"}, {"id", tu.value("toolUseId", "")},
                                   {"name", tu.value("name", "")},
                                   {"input", tu.contains("input") ? tu["input"] : Json::object()}});
            }
        }
    }
    std::string fr = r.value("stopReason", "");
    if (fr == "max_tokens") stopReason = "max_tokens";
    else if (fr == "tool_use") stopReason = "tool_use";
    else if (fr == "end_turn") stopReason = "end_turn";
    if (!text.empty()) content.insert(content.begin(), Json{{"type", "text"}, {"text", text}});
    Json usage = r.value("usage", Json::object());
    return Json{{"id", generateId("msg")}, {"type", "message"}, {"role", "assistant"},
                {"model", ""}, {"content", content}, {"stop_reason", stopReason},
                {"usage", {{"input_tokens", usage.value("inputTokens", 0)},
                           {"output_tokens", usage.value("outputTokens", 0)}}}};
}

} // namespace

std::string ProtocolTransform::family(const std::string& protocol) {
    if (protocol == "anthropic") return "anthropic";
    if (protocol == "openai_responses") return "openai_responses";
    if (protocol == "gemini" || protocol == "vertex" || protocol == "vertex_ai") return "gemini";
    if (protocol == "bedrock" || protocol == "bedrock_converse") return "bedrock";
    // openai_chat, azure_openai and anything unknown share the OpenAI chat shape
    return "openai_chat";
}

std::string ProtocolTransform::toUpstream(const std::string& clientProtocol,
                                          const std::string& upstreamProtocol,
                                          const std::string& body,
                                          const std::string& modelOverride,
                                          bool stream, const Json& settings) {
    Json req;
    if (!tryParseJson(body, req) || !req.is_object()) return body;
    std::string cf = family(clientProtocol);
    std::string uf = family(upstreamProtocol);

    if (!modelOverride.empty()) req["model"] = modelOverride;

    Json out;
    if (cf == uf) {
        if (stream) req["stream"] = true;
        out = req;
    } else if (cf == "anthropic" && uf == "openai_chat") {
        out = anthropicToOpenAIChat(req, stream);
    } else if (cf == "anthropic" && uf == "openai_responses") {
        out = anthropicToOpenAIResponses(req, stream);
    } else if (cf == "anthropic" && uf == "gemini") {
        out = anthropicToGemini(req, stream);
    } else if (cf == "anthropic" && uf == "bedrock") {
        out = anthropicToBedrock(req, stream);
    } else {
        // Best effort: pass through the body unchanged.
        if (stream) req["stream"] = true;
        out = req;
    }

    // When the user disabled "keep media in tool results", strip media blocks
    // from tool results before sending upstream (Anthropic input and OpenAI
    // chat tool messages alike).
    if (settings.is_object() && settings.contains("keepToolMedia") &&
        settings["keepToolMedia"].is_boolean() && !settings["keepToolMedia"].get<bool>()) {
        if (out.contains("messages") && out["messages"].is_array()) {
            for (auto& msg : out["messages"]) {
                if (!msg.is_object() || !msg.contains("content") || !msg["content"].is_array()) continue;
                Json kept = Json::array();
                for (const auto& blk : msg["content"]) {
                    if (blk.is_object() && blk.value("type", "") == "image") continue;
                    if (blk.is_object() && blk.value("type", "") == "image_url") continue;
                    kept.push_back(blk);
                }
                msg["content"] = kept;
            }
        }
    }

    // Merge the user-editable "settings JSON" into the outgoing request body so
    // arbitrary provider-specific fields can be injected.
    if (settings.is_object() && settings.contains("json") && settings["json"].is_object()) {
        for (auto it = settings["json"].begin(); it != settings["json"].end(); ++it)
            out[it.key()] = it.value();
    }
    // Output budget overrides max tokens when the caller left it unset.
    if (settings.is_object()) {
        int budget = settings.value("outputBudget", 0);
        if (budget > 0 && !out.contains("max_tokens") && !out.contains("max_output_tokens") &&
            !out.contains("maxOutputTokens") && !out.contains("maxTokens"))
            out["max_tokens"] = budget;
    }
    return out.dump();
}

std::string ProtocolTransform::toClient(const std::string& upstreamProtocol,
                                        const std::string& clientProtocol,
                                        const std::string& body) {
    Json r;
    if (!tryParseJson(body, r) || !r.is_object()) return body;
    std::string uf = family(upstreamProtocol);
    std::string cf = family(clientProtocol);
    if (cf == uf) return body;
    Json out;
    if (cf == "anthropic" && uf == "openai_chat") out = openAIChatToAnthropic(r);
    else if (cf == "anthropic" && uf == "openai_responses") out = openAIResponsesToAnthropic(r);
    else if (cf == "anthropic" && uf == "gemini") out = geminiToAnthropic(r);
    else if (cf == "anthropic" && uf == "bedrock") out = bedrockToAnthropic(r);
    else return body;
    return out.dump();
}

// ---------------------------------------------------------------------------
// Streaming translator
// ---------------------------------------------------------------------------

namespace ProtocolTransform {

StreamConverter::StreamConverter(const std::string& upstreamProtocol,
                                 const std::string& clientProtocol)
    : upstream_(upstreamProtocol), client_(clientProtocol) {
    upFamily_ = family(upstreamProtocol);
    clFamily_ = family(clientProtocol);
    // Only OpenAI chat and Gemini streaming are translated to Anthropic here.
    active_ = (clFamily_ == "anthropic" && upFamily_ != "anthropic" &&
               (upFamily_ == "openai_chat" || upFamily_ == "gemini"));
}

std::string StreamConverter::event(const std::string& type, const Json& data) {
    return "event: " + type + "\ndata: " + data.dump() + "\n\n";
}

std::string StreamConverter::emitAnthropicStart() {
    if (started_) return "";
    started_ = true;
    if (messageId_.empty()) messageId_ = generateId("msg");
    Json msg = {{"id", messageId_}, {"type", "message"}, {"role", "assistant"},
                {"model", model_}, {"content", Json::array()},
                {"stop_reason", nullptr},
                {"usage", {{"input_tokens", inputTokens_}, {"output_tokens", 0}}}};
    return event("message_start", {{"type", "message_start"}, {"message", msg}});
}

std::string StreamConverter::emitTextDelta(const std::string& text) {
    if (text.empty()) return "";
    std::string out = emitAnthropicStart();
    if (textBlock_ < 0) {
        textBlock_ = nextBlock_++;
        out += event("content_block_start",
                     {{"type", "content_block_start"}, {"index", textBlock_},
                      {"content_block", {{"type", "text"}, {"text", ""}}}});
    }
    out += event("content_block_delta",
                 {{"type", "content_block_delta"}, {"index", textBlock_},
                  {"delta", {{"type", "text_delta"}, {"text", text}}}});
    return out;
}

std::string StreamConverter::emitToolStart(int oaIndex, const std::string& id, const std::string& name) {
    std::string out = emitAnthropicStart();
    if (textBlock_ >= 0) {
        out += event("content_block_stop", {{"type", "content_block_stop"}, {"index", textBlock_}});
        textBlock_ = -1;
    }
    int idx = nextBlock_++;
    toolBlock_[oaIndex] = idx;
    toolId_[oaIndex] = id.empty() ? generateId("toolu") : id;
    out += event("content_block_start",
                 {{"type", "content_block_start"}, {"index", idx},
                  {"content_block", {{"type", "tool_use"}, {"id", toolId_[oaIndex]},
                                     {"name", name}, {"input", Json::object()}}}});
    return out;
}

std::string StreamConverter::emitToolDelta(int oaIndex, const std::string& partial) {
    if (!toolBlock_.count(oaIndex) || partial.empty()) return "";
    return event("content_block_delta",
                 {{"type", "content_block_delta"}, {"index", toolBlock_[oaIndex]},
                  {"delta", {{"type", "input_json_delta"}, {"partial_json", partial}}}});
}

std::string StreamConverter::closeOpenBlocks() {
    std::string out;
    if (textBlock_ >= 0) {
        out += event("content_block_stop", {{"type", "content_block_stop"}, {"index", textBlock_}});
        textBlock_ = -1;
    }
    for (auto& kv : toolBlock_)
        out += event("content_block_stop", {{"type", "content_block_stop"}, {"index", kv.second}});
    toolBlock_.clear();
    return out;
}

std::string StreamConverter::emitAnthropicStop() {
    if (stopped_) return "";
    stopped_ = true;
    std::string out = closeOpenBlocks();
    if (stopReason_.empty()) stopReason_ = "end_turn";
    out += event("message_delta",
                 {{"type", "message_delta"},
                  {"delta", {{"stop_reason", stopReason_}}},
                  {"usage", {{"output_tokens", outputTokens_}}}});
    out += event("message_stop", {{"type", "message_stop"}});
    return out;
}

void StreamConverter::processFrame(const std::string& frame) {
    std::string data;
    std::istringstream ss(frame);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("data:", 0) == 0) {
            std::string v = line.substr(5);
            if (!v.empty() && v[0] == ' ') v.erase(0, 1);
            if (!data.empty()) data += "\n";
            data += v;
        }
    }
    if (data.empty() || data == "[DONE]") {
        if (data == "[DONE]") {
            pendingText_ += emitAnthropicStop();
        }
        return;
    }
    Json j;
    if (!tryParseJson(data, j) || !j.is_object()) return;

    if (upFamily_ == "openai_chat") {
        if (j.contains("id") && messageId_.empty()) messageId_ = j.value("id", "");
        if (j.contains("model") && model_.empty()) model_ = j.value("model", "");
        if (j.contains("usage") && j["usage"].is_object()) {
            const Json& u = j["usage"];
            inputTokens_ = u.value("prompt_tokens", inputTokens_);
            outputTokens_ = u.value("completion_tokens", outputTokens_);
        }
        if (!j.contains("choices") || !j["choices"].is_array() || j["choices"].empty()) return;
        const Json& c = j["choices"][0];
        if (c.contains("delta")) {
            const Json& d = c["delta"];
            if (d.contains("content") && d["content"].is_string())
                pendingText_ += emitTextDelta(d["content"].get<std::string>());
            if (d.contains("tool_calls") && d["tool_calls"].is_array()) {
                for (const auto& tc : d["tool_calls"]) {
                    int idx = tc.value("index", 0);
                    if (!toolBlock_.count(idx)) {
                        std::string name;
                        if (tc.contains("function")) name = tc["function"].value("name", "");
                        pendingText_ += emitToolStart(idx, tc.value("id", ""), name);
                    }
                    if (tc.contains("function") && tc["function"].contains("arguments"))
                        pendingText_ += emitToolDelta(idx, tc["function"].value("arguments", ""));
                }
            }
        }
        if (c.contains("finish_reason") && c["finish_reason"].is_string()) {
            std::string fr = c["finish_reason"].get<std::string>();
            if (fr == "tool_calls") stopReason_ = "tool_use";
            else if (fr == "length") stopReason_ = "max_tokens";
            else if (fr == "stop") stopReason_ = "end_turn";
            else if (!fr.empty()) stopReason_ = fr;
        }
    } else if (upFamily_ == "gemini") {
        if (j.contains("modelVersion") && model_.empty()) model_ = j.value("modelVersion", "");
        if (j.contains("usageMetadata")) {
            const Json& u = j["usageMetadata"];
            inputTokens_ = u.value("promptTokenCount", inputTokens_);
            outputTokens_ = u.value("candidatesTokenCount", outputTokens_);
        }
        if (!j.contains("candidates") || !j["candidates"].is_array() || j["candidates"].empty()) return;
        const Json& c = j["candidates"][0];
        if (c.contains("content") && c["content"].contains("parts")) {
            int fcIdx = 0;
            for (const auto& p : c["content"]["parts"]) {
                if (p.contains("text")) pendingText_ += emitTextDelta(p.value("text", ""));
                else if (p.contains("functionCall")) {
                    const Json& fc = p["functionCall"];
                    int idx = 1000 + fcIdx++;
                    if (!toolBlock_.count(idx))
                        pendingText_ += emitToolStart(idx, fc.value("id", ""), fc.value("name", ""));
                    if (fc.contains("args"))
                        pendingText_ += emitToolDelta(idx, fc["args"].dump());
                }
            }
        }
        if (c.contains("finishReason")) {
            std::string fr = c.value("finishReason", "");
            if (fr == "MAX_TOKENS") stopReason_ = "max_tokens";
            else if (fr == "STOP") stopReason_ = "end_turn";
        }
    }
}

std::string StreamConverter::feed(const char* data, size_t len) {
    if (!active_) return std::string(data, len);
    buffer_.append(data, len);
    std::string out;
    while (true) {
        size_t lf = buffer_.find("\n\n");
        size_t crlf = buffer_.find("\r\n\r\n");
        size_t sep = std::string::npos, sepLen = 0;
        if (lf != std::string::npos && (crlf == std::string::npos || lf < crlf)) { sep = lf; sepLen = 2; }
        else if (crlf != std::string::npos) { sep = crlf; sepLen = 4; }
        if (sep == std::string::npos) break;
        std::string frame = buffer_.substr(0, sep);
        buffer_.erase(0, sep + sepLen);
        processFrame(frame);
        out += pendingText_;
        pendingText_.clear();
    }
    return out;
}

std::string StreamConverter::finish() {
    if (!active_) return "";
    // Process any trailing frame without a blank-line terminator.
    if (!buffer_.empty()) {
        std::string frame = buffer_;
        buffer_.clear();
        processFrame(frame);
    }
    std::string out = pendingText_;
    pendingText_.clear();
    out += emitAnthropicStop();
    return out;
}

} // namespace ProtocolTransform

} // namespace agentlens
