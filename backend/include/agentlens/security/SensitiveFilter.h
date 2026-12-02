#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Masks sensitive values in headers, JSON bodies and free-form log lines.
class SensitiveFilter {
public:
    static SensitiveFilter& instance();

    // Mask Authorization / api-key / x-api-key style header values.
    std::string maskHeaderValue(const std::string& headerName, const std::string& value) const;

    // Return a JSON copy where known secret keys are masked. Large base64 image
    // payloads are replaced by a summary string.
    Json maskJson(const Json& in, bool maskMedia = true) const;

    // Mask secrets inside an arbitrary text (for logs).
    std::string maskText(const std::string& text) const;

    bool isSensitiveKey(const std::string& key) const;

    // Register additional sensitive header names/keys at runtime.
    void addSensitiveKey(const std::string& key);

    // Apply rules from the masking_rules table to a JSON value. Rules are
    // reloaded on every call so CRUD updates take effect without a restart.
    Json applyRules(const Json& in, const std::string& scope) const;

    // Apply rules to free-form text (regex rules).
    std::string applyRulesToText(const std::string& text, const std::string& scope) const;

private:
    SensitiveFilter();
    std::vector<std::string> sensitiveKeys_;
    mutable std::mutex mu_;
};

} // namespace agentlens
