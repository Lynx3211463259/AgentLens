#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Local API key management. Keys are generated as "sk-agentlens-..." and only
// the SHA-256 hash is stored (never the plaintext). The masked form is kept for
// display. Verification hashes the presented key and looks it up.
class LocalKeyManager {
public:
    static LocalKeyManager& instance();

    Json listKeys(const std::string& projectId = "");
    Json getKey(const std::string& id);
    // Returns the full plaintext key exactly once at creation.
    Json createKey(const Json& input);
    Json updateKey(const std::string& id, const Json& input);
    bool deleteKey(const std::string& id);

    // Verify a presented bearer key. On success fills outKeyId, outProjectId,
    // outModelBinding and increments usage. Returns false if invalid/disabled.
    bool verify(const std::string& presentedKey, std::string& outKeyId,
                std::string& outProjectId, std::string& outModelBinding,
                std::string& outRuleBinding, std::string& outError);

    // If no keys exist, create a default one and return its plaintext.
    std::string ensureDefaultKey();

private:
    LocalKeyManager() = default;
    Json rowToJson(const Json& row);
    mutable std::mutex mu_;
};

} // namespace agentlens
