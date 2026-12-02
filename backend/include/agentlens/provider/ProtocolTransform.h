#pragma once
#include <string>
#include <map>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Converts between the client-facing protocol (typically Anthropic Messages as
// spoken by Claude Code) and an upstream provider's wire format. Only the
// request body and the (non-streaming) response body are translated here;
// streaming translation is handled by StreamConverter.
//
// Supported upstream families: openai_chat (incl. azure), openai_responses,
// gemini (incl. vertex), bedrock (Converse). When the upstream family matches
// the client family the body is passed through unchanged (only the model field
// is rewritten when an override is supplied).
namespace ProtocolTransform {

// Map a concrete protocol id to its wire-format family.
std::string family(const std::string& protocol);

// Translate a client request body into the upstream wire format. `modelOverride`
// (may be empty) rewrites the outgoing model. `settings` carries model-level
// settings (output budget, JSON merge, tool media retention).
std::string toUpstream(const std::string& clientProtocol, const std::string& upstreamProtocol,
                       const std::string& body, const std::string& modelOverride,
                       bool stream, const Json& settings);

// Translate a buffered (non-streaming) upstream response back into the client
// wire format. If the families match the body is returned unchanged.
std::string toClient(const std::string& upstreamProtocol, const std::string& clientProtocol,
                     const std::string& body);

// Stateful streaming translator: feed raw upstream SSE bytes, receive
// client-format SSE bytes. Emits Anthropic events when the client protocol is
// anthropic.
class StreamConverter {
public:
    StreamConverter(const std::string& upstreamProtocol, const std::string& clientProtocol);
    // Feed upstream bytes; returns bytes to send to the client (possibly empty).
    std::string feed(const char* data, size_t len);
    // Flush any buffered state at end of stream.
    std::string finish();
    bool active() const { return active_; }

private:
    void processFrame(const std::string& frame);
    std::string emitAnthropicStart();
    std::string emitTextDelta(const std::string& text);
    std::string emitToolStart(int oaIndex, const std::string& id, const std::string& name);
    std::string emitToolDelta(int oaIndex, const std::string& partial);
    std::string closeOpenBlocks();
    std::string emitAnthropicStop();
    std::string event(const std::string& type, const Json& data);

    std::string upstream_;
    std::string client_;
    std::string upFamily_;
    std::string clFamily_;
    bool active_ = false;
    std::string buffer_;

    bool started_ = false;
    bool stopped_ = false;
    std::string messageId_;
    std::string model_;
    int nextBlock_ = 0;
    int textBlock_ = -1;
    std::map<int, int> toolBlock_;      // upstream tool index -> anthropic block index
    std::map<int, std::string> toolId_; // upstream tool index -> tool call id
    std::string stopReason_;
    int inputTokens_ = 0;
    int outputTokens_ = 0;
    std::string pendingText_;
};

} // namespace ProtocolTransform
} // namespace agentlens
