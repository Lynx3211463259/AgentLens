#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "agentlens/provider/ProviderManager.h"

namespace agentlens {

using Json = nlohmann::json;

// Outcome of a compaction attempt. `newBody` is only meaningful when `applied`.
struct CompactionResult {
    bool applied = false;          // body was rewritten
    bool skipped = false;          // disabled, below threshold, or nothing to drop
    std::string reason;            // why skipped (empty when applied)
    int contextWindow = 0;         // resolved model window
    int effectiveWindow = 0;       // window - summary reserve
    int threshold = 0;             // effective - auto-compact buffer
    int preTokens = 0;             // estimated tokens before compaction
    int postTokens = 0;            // estimated tokens after compaction
    int messagesBefore = 0;
    int messagesAfter = 0;
    int messagesSummarized = 0;
    std::string summaryText;       // deterministic summary that replaced the head
    Json newBody = Json::object(); // rewritten request body (applied only)
};

// Applies cc-haha's auto-compact window/threshold math and rewrites an outgoing
// request body so the conversation fits. Summaries are generated locally (the
// proxy cannot synchronously call the upstream again to summarize), but the
// boundary marker and summary prefix mirror cc-haha so behaviour is familiar.
class ContextCompactor {
public:
    static ContextCompactor& instance();

    // Resolve the model's context window from model.settings.context tiers,
    // falling back to contextLength then the configured default.
    int contextWindowFor(const ModelRecord& model) const;
    // window - min(maxOutput, summaryCap, floor(window*fraction)).
    int effectiveWindowFor(int contextWindow, int maxOutput) const;
    // effectiveWindow - min(buffer, floor(effectiveWindow/3)).
    int thresholdFor(int effectiveWindow) const;

    // Estimate tokens for a whole request body (messages/system/tools).
    int estimateBodyTokens(const Json& body) const;

    // Compact `body` when its estimated size reaches the auto-compact threshold.
    // `trigger` is recorded on the compaction record ("auto").
    CompactionResult maybeCompact(const Json& body, const ModelRecord& model,
                                  const std::string& trigger = "auto") const;
};

} // namespace agentlens
