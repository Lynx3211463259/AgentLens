#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

struct TokenEstimate {
    int inputTokens = 0;
    int outputTokens = 0;
    int totalTokens = 0;
    std::string source = "estimate"; // provider | estimate | manual | unknown
};

// Token accounting. Distinguishes provider-reported usage from local estimates
// and manual entries. Estimates are heuristic and clearly labeled.
class TokenAnalyzer {
public:
    static TokenAnalyzer& instance();

    // Heuristic estimate: ~4 ASCII chars/token, CJK chars ~1 token each.
    int estimateTextTokens(const std::string& text) const;
    int estimateMessagesTokens(const Json& messages) const;

    TokenEstimate forRequest(const Json& requestBody) const;
    TokenEstimate forResponse(const Json& responseBody) const;

    // Merge provider-reported usage (takes precedence).
    TokenEstimate mergeProviderUsage(const TokenEstimate& estimate, const Json& usage) const;
};

} // namespace agentlens
