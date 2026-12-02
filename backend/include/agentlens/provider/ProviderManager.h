#pragma once
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include "agentlens/parser/RequestParser.h"

namespace agentlens {

using Json = nlohmann::json;

struct ProviderRecord {
    std::string id;
    std::string projectId;
    std::string name;
    std::string category;
    std::string protocol;
    std::string baseUrl;
    std::string defaultModel;
    int timeoutMs = 60000;
    int retries = 0;
    int retryIntervalMs = 1000;
    Json headers = Json::object();
    bool tlsVerify = true;
    std::string proxyUrl;
    bool enabled = true;
    std::string icon;
    std::string notes;
    bool hasKey = false;
    std::string keyMasked;
    std::string failoverGroup;
    int priority = 100;
    std::string networkMode = "global";
    Json settings = Json::object();
};

struct ModelRecord {
    std::string id;
    std::string providerId;
    std::string modelId;
    std::string name;
    std::string protocol;
    std::string type = "chat";
    bool enabled = true;
    int contextLength = 0;
    int maxOutput = 0;
    double priceInput = 0;
    double priceOutput = 0;
    double priceCache = 0;
    double priceReasoning = 0;
    std::string currency = "USD";
    std::string priceUnit = "per_1m_tokens";
    Json capabilities = Json::object();
    bool isDefault = false;
    std::string notes;
    Json settings = Json::object();
};

// Manages provider + model configuration, credential decryption, and adapter
// selection. All DB access goes through DatabaseManager.
class ProviderManager {
public:
    static ProviderManager& instance();

    // CRUD
    Json listProviders(const std::string& projectId = "");
    Json getProvider(const std::string& id);
    Json createProvider(const Json& input);
    Json updateProvider(const std::string& id, const Json& input);
    bool deleteProvider(const std::string& id);
    bool setProviderKey(const std::string& id, const std::string& apiKey);

    Json listModels(const std::string& providerId = "", const std::string& projectId = "");
    Json getModel(const std::string& id);
    Json createModel(const Json& input);
    Json updateModel(const std::string& id, const Json& input);
    bool deleteModel(const std::string& id);

    // Resolve provider + model for a request. If model not found, tries to match
    // by model string among enabled models, else falls back to provider default.
    bool resolve(const std::string& modelName, const std::string& projectId,
                 ProviderRecord& outProvider, ModelRecord& outModel);

    // Ordered candidates for failover: primary first, then providers with the
    // same failover group sorted by priority, then other matched models.
    std::vector<std::pair<ProviderRecord, ModelRecord>> resolveCandidates(
        const std::string& modelName, const std::string& projectId);

    bool getDecryptedKey(const std::string& providerId, std::string& key);
    Json testConnection(const std::string& providerId, const std::string& modelName);
    Json listRemoteModels(const Json& input);
    Json testConnection(const Json& input);
    bool getDecryptedImageKey(const std::string& providerId, std::string& key);

    // Resolve the effective upstream wire protocol for a provider+model. The
    // model-level "API format" setting (settings.apiFormat) wins; otherwise the
    // provider protocol is used.
    std::string upstreamProtocolFor(const ProviderRecord& provider, const ModelRecord& model) const;

    // Build an upstream request from a normalized provider + original headers/body.
    struct UpstreamSpec {
        std::string url;
        std::string method;
        std::vector<std::pair<std::string, std::string>> headers;
        std::string body;
        std::string protocol;
        int timeoutMs = 60000;
        bool tlsVerify = true;
        std::string proxyUrl;
    };
    UpstreamSpec buildUpstream(const ProviderRecord& provider, const ModelRecord& model,
                               const std::string& path, const std::string& bodyText,
                               const std::vector<std::pair<std::string, std::string>>& clientHeaders,
                               const std::string& apiKey, const std::string& sourceProtocol = "");

private:
    ProviderManager() = default;
    Json rowToProvider(const Json& row);
    Json rowToModel(const Json& row);
};

} // namespace agentlens
