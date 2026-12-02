#include "agentlens/analytics/TokenAnalyzer.h"
#include "agentlens/utils/JsonUtil.h"

namespace agentlens {

TokenAnalyzer& TokenAnalyzer::instance() {
    static TokenAnalyzer inst;
    return inst;
}

int TokenAnalyzer::estimateTextTokens(const std::string& text) const {
    if (text.empty()) return 0;
    int ascii = 0, cjk = 0;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x80) { ascii++; i++; }
        else {
            // count a multibyte sequence as one CJK-ish token
            int len = 1;
            if ((c & 0xE0) == 0xC0) len = 2;
            else if ((c & 0xF0) == 0xE0) len = 3;
            else if ((c & 0xF8) == 0xF0) len = 4;
            cjk++;
            i += len;
        }
    }
    int tokens = (ascii + 3) / 4 + cjk;
    return tokens;
}

int TokenAnalyzer::estimateMessagesTokens(const Json& messages) const {
    if (!messages.is_array()) return 0;
    int total = 0;
    for (const auto& m : messages) {
        // ~4 tokens overhead per message
        total += 4;
        if (m.is_object()) {
            if (m.contains("content")) {
                const Json& c = m["content"];
                if (c.is_string()) total += estimateTextTokens(c.get<std::string>());
                else total += estimateTextTokens(c.dump());
            }
            if (m.contains("role")) total += 1;
        }
    }
    return total;
}

TokenEstimate TokenAnalyzer::forRequest(const Json& body) const {
    TokenEstimate t;
    t.source = "estimate";
    if (!body.is_object()) return t;
    int tokens = 0;
    if (body.contains("messages")) tokens += estimateMessagesTokens(body["messages"]);
    if (body.contains("input")) {
        if (body["input"].is_string()) tokens += estimateTextTokens(body["input"].get<std::string>());
        else tokens += estimateMessagesTokens(body["input"]);
    }
    if (body.contains("contents")) tokens += estimateMessagesTokens(body["contents"]);
    if (body.contains("system")) {
        if (body["system"].is_string()) tokens += estimateTextTokens(body["system"].get<std::string>());
        else tokens += estimateTextTokens(body["system"].dump());
    }
    if (body.contains("instructions")) tokens += estimateTextTokens(body["instructions"].dump());
    if (body.contains("tools")) tokens += estimateTextTokens(body["tools"].dump());
    t.inputTokens = tokens;
    t.totalTokens = tokens;
    return t;
}

TokenEstimate TokenAnalyzer::forResponse(const Json& body) const {
    TokenEstimate t;
    t.source = "estimate";
    if (!body.is_object()) return t;
    std::string text;
    if (body.contains("choices") && body["choices"].is_array() && !body["choices"].empty()) {
        const Json& c0 = body["choices"][0];
        if (c0.contains("message") && c0["message"].contains("content")) {
            const Json& ct = c0["message"]["content"];
            text = ct.is_string() ? ct.get<std::string>() : ct.dump();
        }
    } else if (body.contains("content") && body["content"].is_array()) {
        for (const auto& b : body["content"]) if (b.value("type", "") == "text") text += b.value("text", "");
    } else if (body.contains("candidates") && body["candidates"].is_array() && !body["candidates"].empty()) {
        const Json& c0 = body["candidates"][0];
        if (c0.contains("content") && c0["content"].contains("parts"))
            for (const auto& p : c0["content"]["parts"]) if (p.contains("text")) text += p["text"].get<std::string>();
    }
    t.outputTokens = estimateTextTokens(text);
    t.totalTokens = t.outputTokens;
    return t;
}

TokenEstimate TokenAnalyzer::mergeProviderUsage(const TokenEstimate& estimate, const Json& usage) const {
    TokenEstimate t = estimate;
    if (!usage.is_object() || usage.empty()) return t;
    bool has = usage.contains("prompt_tokens") || usage.contains("input_tokens") ||
               usage.contains("promptTokenCount");
    if (!has) return t;
    t.source = "provider";
    t.inputTokens = usage.value("prompt_tokens", usage.value("input_tokens", usage.value("promptTokenCount", 0)));
    t.outputTokens = usage.value("completion_tokens", usage.value("output_tokens", usage.value("candidatesTokenCount", 0)));
    t.totalTokens = usage.value("total_tokens", usage.value("totalTokenCount", t.inputTokens + t.outputTokens));
    return t;
}

} // namespace agentlens
