#include "agentlens/analytics/ContextCompactor.h"
#include "agentlens/analytics/TokenAnalyzer.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/utils/StringUtil.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace agentlens {

namespace {

// cc-haha prefixes every compacted conversation with this line so the model
// knows the head was replaced. We keep the wording identical.
const char* kContinuationPrefix =
    "This session is being continued from a previous conversation that ran out "
    "of context. The summary below covers the earlier portion of the conversation.";

bool isSystemRole(const std::string& role) {
    return role == "system" || role == "developer";
}

std::string roleOf(const Json& m) {
    if (!m.is_object()) return "";
    return m.value("role", "");
}

std::string textOf(const Json& m) {
    if (!m.is_object()) return "";
    if (!m.contains("content")) return "";
    const Json& c = m["content"];
    if (c.is_string()) return c.get<std::string>();
    if (c.is_array()) {
        std::string out;
        for (const auto& b : c) {
            if (b.is_object() && b.value("type", "") == "text") out += b.value("text", "");
            else if (b.is_string()) out += b.get<std::string>();
        }
        return out;
    }
    return "";
}

std::string truncate(const std::string& s, size_t maxLen) {
    if (s.size() <= maxLen) return s;
    return s.substr(0, maxLen) + "…";
}

// Build a deterministic summary of the dropped head. The proxy forwards on the
// request thread and must not issue another upstream call to summarize, so we
// extract the salient facts (counts, tools, first intent, last state) locally.
std::string buildSummary(const std::vector<Json>& dropped) {
    int userMsgs = 0, assistantMsgs = 0, toolMsgs = 0;
    std::vector<std::string> toolNames;
    std::string firstUser;
    std::string lastAssistant;

    for (const auto& m : dropped) {
        std::string role = roleOf(m);
        if (role == "user") {
            ++userMsgs;
            if (firstUser.empty()) firstUser = truncate(textOf(m), 400);
        } else if (role == "assistant" || role == "model") {
            ++assistantMsgs;
            std::string t = textOf(m);
            if (!t.empty()) lastAssistant = truncate(t, 400);
        } else if (role == "tool") {
            ++toolMsgs;
        }
        // Collect tool call names from assistant messages.
        if (m.is_object() && m.contains("tool_calls") && m["tool_calls"].is_array()) {
            for (const auto& tc : m["tool_calls"]) {
                std::string name = tc.is_object() && tc.contains("function")
                                       ? tc["function"].value("name", "")
                                       : tc.value("name", "");
                if (!name.empty() &&
                    std::find(toolNames.begin(), toolNames.end(), name) == toolNames.end())
                    toolNames.push_back(name);
            }
        }
    }

    std::ostringstream ss;
    ss << "Summary:\n";
    ss << "- Earlier conversation: " << userMsgs << " user, " << assistantMsgs
       << " assistant, " << toolMsgs << " tool message(s).\n";
    if (!toolNames.empty()) {
        ss << "- Tools used: ";
        for (size_t i = 0; i < toolNames.size(); ++i) {
            if (i) ss << ", ";
            ss << toolNames[i];
        }
        ss << ".\n";
    }
    if (!firstUser.empty()) ss << "- Initial user intent: " << firstUser << "\n";
    if (!lastAssistant.empty()) ss << "- Last assistant state: " << lastAssistant << "\n";
    return ss.str();
}

// Ensure the kept window never begins with an orphaned tool result. Walk back to
// include the assistant message that declared the matching tool_calls.
size_t adjustKeepStart(const std::vector<Json>& conv, size_t start) {
    while (start > 0 && start < conv.size() && roleOf(conv[start]) == "tool") {
        --start;
    }
    return start;
}

} // namespace

ContextCompactor& ContextCompactor::instance() {
    static ContextCompactor inst;
    return inst;
}

int ContextCompactor::contextWindowFor(const ModelRecord& model) const {
    auto& cfg = ConfigManager::instance();
    int fallback = cfg.getInt("compression.contextWindowFallback", 200000);
    Json ctx = model.settings.is_object() ? model.settings.value("context", Json::object())
                                          : Json::object();
    std::string tier = "main";
    std::string mid = toLower(model.modelId);
    if (mid.find("opus") != std::string::npos) tier = "opus";
    else if (mid.find("sonnet") != std::string::npos) tier = "sonnet";
    else if (mid.find("haiku") != std::string::npos) tier = "haiku";
    else if (mid.find("fable") != std::string::npos) tier = "fable";

    int window = 0;
    if (ctx.is_object()) {
        // A blank/zero alias window inherits the main model's window.
        if (ctx.contains(tier) && ctx[tier].is_number()) window = ctx[tier].get<int>();
        if (window <= 0 && ctx.contains("main") && ctx["main"].is_number())
            window = ctx["main"].get<int>();
        // A blank/zero fallback also inherits the main window before
        // contextLength / the built-in fallback are consulted.
        if (window <= 0 && ctx.contains("fallback") && ctx["fallback"].is_number())
            window = ctx["fallback"].get<int>();
        Json oneM = ctx.contains("oneM") ? ctx["oneM"] : Json::object();
        if (oneM.is_object()) {
            bool flag = oneM.value(tier, false) || oneM.value("main", false);
            if (flag) window = std::max(window, 1000000);
        }
    }
    if (window <= 0) window = model.contextLength;
    if (window <= 0) window = fallback;
    return window;
}

int ContextCompactor::effectiveWindowFor(int contextWindow, int maxOutput) const {
    auto& cfg = ConfigManager::instance();
    if (contextWindow <= 0) return 0;
    int summaryCap = cfg.getInt("compression.maxOutputTokensForSummary", 20000);
    double fraction = cfg.getDouble("compression.maxSummaryReserveFraction", 0.25);
    int reserved = std::min(summaryCap, (int)std::floor(contextWindow * fraction));
    if (maxOutput > 0) reserved = std::min(reserved, maxOutput);
    int effective = contextWindow - reserved;
    return effective > 0 ? effective : 0;
}

int ContextCompactor::thresholdFor(int effectiveWindow) const {
    auto& cfg = ConfigManager::instance();
    if (effectiveWindow <= 0) return 0;
    int buffer = cfg.getInt("compression.autoCompactBufferTokens", 13000);
    buffer = std::min(buffer, (int)std::floor(effectiveWindow / 3.0));
    int threshold = effectiveWindow - buffer;
    return threshold > 0 ? threshold : 0;
}

int ContextCompactor::estimateBodyTokens(const Json& body) const {
    return TokenAnalyzer::instance().forRequest(body).inputTokens;
}

CompactionResult ContextCompactor::maybeCompact(const Json& body, const ModelRecord& model,
                                                const std::string& trigger) const {
    CompactionResult r;
    auto& cfg = ConfigManager::instance();
    r.contextWindow = contextWindowFor(model);
    r.effectiveWindow = effectiveWindowFor(r.contextWindow, model.maxOutput);
    r.threshold = thresholdFor(r.effectiveWindow);

    if (!cfg.getBool("compression.enabled", true) || !cfg.getBool("compression.autoCompact", true)) {
        r.skipped = true;
        r.reason = "compaction disabled";
        return r;
    }
    if (!body.is_object()) {
        r.skipped = true;
        r.reason = "body is not an object";
        return r;
    }

    // Pick the message array for the request protocol.
    std::string arrayKey;
    if (body.contains("messages") && body["messages"].is_array()) arrayKey = "messages";
    else if (body.contains("contents") && body["contents"].is_array()) arrayKey = "contents";
    else {
        r.skipped = true;
        r.reason = "no messages array";
        return r;
    }

    const Json& arr = body[arrayKey];
    r.messagesBefore = (int)arr.size();
    r.preTokens = estimateBodyTokens(body);

    if (r.threshold <= 0 || r.preTokens < r.threshold) {
        r.skipped = true;
        r.reason = "below threshold";
        return r;
    }

    // Split leading system/developer messages (never summarized) from the
    // conversation body.
    size_t prefixEnd = 0;
    while (prefixEnd < arr.size() && isSystemRole(roleOf(arr[prefixEnd]))) ++prefixEnd;

    std::vector<Json> conv;
    conv.reserve(arr.size() - prefixEnd);
    for (size_t i = prefixEnd; i < arr.size(); ++i) conv.push_back(arr[i]);

    int maxKeep = cfg.getInt("compression.maxKeptMessages", 8);
    if (maxKeep < 1) maxKeep = 1;
    if ((int)conv.size() <= maxKeep) {
        r.skipped = true;
        r.reason = "conversation too short to compact";
        return r;
    }

    size_t keepStart = conv.size() - (size_t)maxKeep;
    keepStart = adjustKeepStart(conv, keepStart);
    if (keepStart == 0) {
        r.skipped = true;
        r.reason = "nothing to summarize";
        return r;
    }

    std::vector<Json> dropped(conv.begin(), conv.begin() + keepStart);
    r.summaryText = buildSummary(dropped);
    r.messagesSummarized = (int)dropped.size();

    // Build the replacement user message: continuation prefix + deterministic
    // summary, matching cc-haha's compacted-conversation opening.
    std::string summaryContent = std::string(kContinuationPrefix) + "\n\n" + r.summaryText;
    Json summaryMsg = Json::object();
    summaryMsg["role"] = "user";
    summaryMsg["content"] = summaryContent;

    Json newArr = Json::array();
    for (size_t i = 0; i < prefixEnd; ++i) newArr.push_back(arr[i]);
    newArr.push_back(summaryMsg);
    for (size_t i = keepStart; i < conv.size(); ++i) newArr.push_back(conv[i]);

    Json newBody = body;
    newBody[arrayKey] = newArr;

    r.newBody = newBody;
    r.postTokens = estimateBodyTokens(newBody);
    r.messagesAfter = (int)newArr.size();
    r.applied = true;
    r.reason = trigger;
    return r;
}

} // namespace agentlens
