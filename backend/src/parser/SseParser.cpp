#include "agentlens/parser/SseParser.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"

#include <sstream>

namespace agentlens {

void SseParser::feed(const char* data, size_t len) {
    buffer_.append(data, len);
    // SSE frames end with a blank line (\n\n or \r\n\r\n)
    size_t pos;
    while (true) {
        size_t lf = buffer_.find("\n\n");
        size_t crlf = buffer_.find("\r\n\r\n");
        size_t sep = std::string::npos;
        size_t sepLen = 0;
        if (lf != std::string::npos && (crlf == std::string::npos || lf < crlf)) {
            sep = lf; sepLen = 2;
        } else if (crlf != std::string::npos) {
            sep = crlf; sepLen = 4;
        }
        if (sep == std::string::npos) break;
        std::string frame = buffer_.substr(0, sep);
        buffer_.erase(0, sep + sepLen);
        SseEvent ev;
        ev.index = index_++;
        ev.timestampMs = nowMillis();
        std::istringstream ss(frame);
        std::string line;
        std::string dataAccum;
        while (std::getline(ss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (line[0] == ':') continue; // comment
            size_t colon = line.find(':');
            std::string field = (colon == std::string::npos) ? line : line.substr(0, colon);
            std::string val = (colon == std::string::npos) ? "" : line.substr(colon + 1);
            if (!val.empty() && val[0] == ' ') val.erase(0, 1);
            if (field == "event") ev.event = val;
            else if (field == "data") {
                if (!dataAccum.empty()) dataAccum += "\n";
                dataAccum += val;
            } else if (field == "id") ev.id = val;
        }
        ev.data = dataAccum;
        pending_.push_back(std::move(ev));
    }
}

std::vector<SseEvent> SseParser::takeEvents() {
    std::vector<SseEvent> out;
    out.swap(pending_);
    return out;
}

std::vector<SseEvent> SseParser::parseAll(const std::string& text) {
    SseParser p;
    p.feed(text.data(), text.size());
    return p.takeEvents();
}

Json SseParser::aggregateOpenAI(const std::vector<SseEvent>& events) {
    std::string text;
    Json toolCalls = Json::array();
    std::map<int, Json> toolMap;
    std::string finishReason;
    Json usage = Json::object();
    std::string model;
    std::string id;
    for (const auto& ev : events) {
        if (ev.data.empty() || ev.data == "[DONE]") continue;
        Json j;
        if (!tryParseJson(ev.data, j)) continue;
        if (j.contains("model")) model = j.value("model", model);
        if (j.contains("id")) id = j.value("id", id);
        if (j.contains("usage") && j["usage"].is_object()) usage = j["usage"];
        if (!j.contains("choices") || !j["choices"].is_array() || j["choices"].empty()) continue;
        const Json& c = j["choices"][0];
        if (c.contains("delta")) {
            const Json& d = c["delta"];
            if (d.contains("content") && d["content"].is_string()) text += d["content"].get<std::string>();
            if (d.contains("tool_calls") && d["tool_calls"].is_array()) {
                for (const auto& tc : d["tool_calls"]) {
                    int idx = tc.value("index", 0);
                    if (!toolMap.count(idx)) toolMap[idx] = {{"id", ""}, {"name", ""}, {"arguments", ""}};
                    Json& t = toolMap[idx];
                    if (tc.contains("id")) t["id"] = tc.value("id", "");
                    if (tc.contains("function")) {
                        if (tc["function"].contains("name")) t["name"] = t["name"].get<std::string>() + tc["function"].value("name", "");
                        if (tc["function"].contains("arguments")) t["arguments"] = t["arguments"].get<std::string>() + tc["function"].value("arguments", "");
                    }
                }
            }
        }
        if (c.contains("finish_reason") && c["finish_reason"].is_string())
            finishReason = c["finish_reason"].get<std::string>();
    }
    for (auto& kv : toolMap) toolCalls.push_back(kv.second);
    Json out;
    out["text"] = text;
    out["toolCalls"] = toolCalls;
    out["finishReason"] = finishReason;
    out["usage"] = usage;
    out["model"] = model;
    out["id"] = id;
    return out;
}

Json SseParser::aggregateAnthropic(const std::vector<SseEvent>& events) {
    std::string text;
    Json toolCalls = Json::array();
    std::map<int, Json> toolMap;
    std::string finishReason;
    Json usage = Json::object();
    std::string model;
    for (const auto& ev : events) {
        Json j;
        if (!tryParseJson(ev.data, j)) continue;
        std::string type = j.value("type", ev.event);
        if (type == "message_start" && j.contains("message")) {
            model = j["message"].value("model", "");
            if (j["message"].contains("usage")) usage = j["message"]["usage"];
        } else if (type == "content_block_start" && j.contains("content_block")) {
            const Json& cb = j["content_block"];
            if (cb.value("type", "") == "tool_use") {
                int idx = j.value("index", 0);
                toolMap[idx] = {{"id", cb.value("id", "")}, {"name", cb.value("name", "")}, {"arguments", ""}};
            }
        } else if (type == "content_block_delta" && j.contains("delta")) {
            const Json& d = j["delta"];
            if (d.value("type", "") == "text_delta") text += d.value("text", "");
            else if (d.value("type", "") == "thinking_delta") text += d.value("thinking", "");
            else if (d.value("type", "") == "input_json_delta") {
                int idx = j.value("index", 0);
                if (toolMap.count(idx))
                    toolMap[idx]["arguments"] = toolMap[idx]["arguments"].get<std::string>() + d.value("partial_json", "");
            }
        } else if (type == "message_delta") {
            if (j.contains("delta")) finishReason = j["delta"].value("stop_reason", finishReason);
            if (j.contains("usage")) usage = j["usage"];
        }
    }
    for (auto& kv : toolMap) toolCalls.push_back(kv.second);
    Json out;
    out["text"] = text;
    out["toolCalls"] = toolCalls;
    out["finishReason"] = finishReason;
    out["usage"] = usage;
    out["model"] = model;
    return out;
}

Json SseParser::aggregateGemini(const std::vector<SseEvent>& events) {
    std::string text;
    Json toolCalls = Json::array();
    std::string finishReason;
    Json usage = Json::object();
    std::string model;
    for (const auto& ev : events) {
        Json j;
        if (!tryParseJson(ev.data, j)) continue;
        if (j.contains("modelVersion")) model = j.value("modelVersion", "");
        if (j.contains("usageMetadata")) usage = j["usageMetadata"];
        if (!j.contains("candidates") || !j["candidates"].is_array() || j["candidates"].empty()) continue;
        const Json& c = j["candidates"][0];
        if (c.contains("content") && c["content"].contains("parts")) {
            for (const auto& p : c["content"]["parts"]) {
                if (p.contains("text")) text += p["text"].get<std::string>();
                else if (p.contains("functionCall")) {
                    toolCalls.push_back({{"id", p["functionCall"].value("id", "")},
                                          {"name", p["functionCall"].value("name", "")},
                                          {"arguments", p["functionCall"].contains("args") ? p["functionCall"]["args"].dump() : "{}"}});
                }
            }
        }
        if (c.contains("finishReason")) finishReason = c.value("finishReason", finishReason);
    }
    Json out;
    out["text"] = text;
    out["toolCalls"] = toolCalls;
    out["finishReason"] = finishReason;
    out["usage"] = usage;
    out["model"] = model;
    return out;
}

} // namespace agentlens
