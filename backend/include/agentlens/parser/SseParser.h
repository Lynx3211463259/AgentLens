#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

struct SseEvent {
    std::string event;      // optional event name
    std::string data;       // concatenated data lines
    std::string id;
    int index = 0;
    int64_t timestampMs = 0;
};

// Incremental SSE parser: feed chunks, get complete events out.
class SseParser {
public:
    void feed(const char* data, size_t len);
    std::vector<SseEvent> takeEvents();

    // Static aggregate: parse a full SSE text into events.
    static std::vector<SseEvent> parseAll(const std::string& text);

    // Aggregate SSE events from OpenAI/Anthropic/Gemini into a unified text +
    // tool calls + usage summary JSON.
    static Json aggregateOpenAI(const std::vector<SseEvent>& events);
    static Json aggregateAnthropic(const std::vector<SseEvent>& events);
    static Json aggregateGemini(const std::vector<SseEvent>& events);

private:
    std::string buffer_;
    std::vector<SseEvent> pending_;
    int index_ = 0;
};

} // namespace agentlens
