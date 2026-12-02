#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

struct ToolCallInfo {
    std::string id;
    std::string name;
    std::string arguments;   // JSON string as returned by provider
};

struct MessageInfo {
    std::string role;        // system, developer, user, assistant, tool
    std::string content;     // text content (or empty)
    std::vector<Json> contentBlocks; // multimodal blocks
    std::vector<ToolCallInfo> toolCalls;
    std::string toolCallId;
    std::string name;
    size_t length = 0;
};

struct ToolDefinition {
    std::string name;
    std::string description;
    Json schema;
};

// Normalized view of a request across protocols.
struct ParsedRequest {
    std::string protocol;          // openai_chat, openai_responses, anthropic, gemini
    std::string model;
    bool stream = false;
    std::string systemPrompt;
    std::vector<MessageInfo> messages;
    std::vector<ToolDefinition> tools;
    Json parameters = Json::object();  // temperature, top_p, max_tokens, etc.
    Json raw = Json::object();         // full original JSON
    bool hasMultimodal = false;
    size_t estimatedPromptChars = 0;
    std::string parseError;
    bool parsed = false;
};

struct UsageInfo {
    int promptTokens = 0;
    int completionTokens = 0;
    int totalTokens = 0;
    int cacheTokens = 0;
    int reasoningTokens = 0;
    bool present = false;
};

// Normalized view of a response.
struct ParsedResponse {
    std::string protocol;
    std::string model;
    std::string assistantText;
    std::vector<ToolCallInfo> toolCalls;
    std::string finishReason;
    UsageInfo usage;
    Json raw = Json::object();
    bool parsed = false;
    std::string parseError;
};

class RequestParser {
public:
    // Detect protocol from path + body.
    static std::string detectProtocol(const std::string& path, const Json& body,
                                      const std::string& explicitProtocol = "");
    static ParsedRequest parse(const std::string& path, const std::string& bodyText,
                               const std::string& explicitProtocol = "");
    static ParsedRequest parseOpenAI(const Json& body);
    static ParsedRequest parseAnthropic(const Json& body);
    static ParsedRequest parseGemini(const std::string& path, const Json& body);
    static ParsedRequest parseOpenAIResponses(const Json& body);
    static ParsedRequest parseMcp(const Json& body);
};

class ResponseParser {
public:
    static ParsedResponse parse(const std::string& protocol, const std::string& bodyText);
    static ParsedResponse parseOpenAI(const Json& body);
    static ParsedResponse parseAnthropic(const Json& body);
    static ParsedResponse parseGemini(const Json& body);
    static ParsedResponse parseOpenAIResponses(const Json& body);
    static ParsedResponse parseMcp(const Json& body);
    // Aggregate a buffered SSE stream into a final response.
    static ParsedResponse parseSseAggregate(const std::string& protocol, const std::string& sseText);
};

} // namespace agentlens
