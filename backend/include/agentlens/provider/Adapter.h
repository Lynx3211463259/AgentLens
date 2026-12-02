#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

using HeaderList = std::vector<std::pair<std::string, std::string>>;

// Protocol adapters translate between the local proxy surface and an upstream
// provider. Each adapter knows how to:
//  - construct auth headers from a real key
//  - adjust the upstream path (e.g. Gemini appends ?key= or uses x-goog-api-key)
//  - normalize a provider response into a common ParsedResponse (done by
//    ResponseParser, adapters only adjust headers/paths here)
struct AdapterResult {
    std::string url;
    HeaderList headers;
    std::string body;
    std::string protocol;
    bool ok = true;
    std::string error;
};

class ProviderAdapter {
public:
    virtual ~ProviderAdapter() = default;
    virtual std::string protocol() const = 0;
    virtual AdapterResult build(const std::string& baseUrl, const std::string& apiKey,
                                const std::string& path, const std::string& body,
                                const HeaderList& clientHeaders,
                                const Json& providerHeaders) = 0;
};

class OpenAIAdapter : public ProviderAdapter {
public:
    std::string protocol() const override { return "openai_chat"; }
    AdapterResult build(const std::string& baseUrl, const std::string& apiKey,
                        const std::string& path, const std::string& body,
                        const HeaderList& clientHeaders, const Json& providerHeaders) override;
};

class AnthropicAdapter : public ProviderAdapter {
public:
    std::string protocol() const override { return "anthropic"; }
    AdapterResult build(const std::string& baseUrl, const std::string& apiKey,
                        const std::string& path, const std::string& body,
                        const HeaderList& clientHeaders, const Json& providerHeaders) override;
};

class GeminiAdapter : public ProviderAdapter {
public:
    std::string protocol() const override { return "gemini"; }
    AdapterResult build(const std::string& baseUrl, const std::string& apiKey,
                        const std::string& path, const std::string& body,
                        const HeaderList& clientHeaders, const Json& providerHeaders) override;
};

class CustomAdapter : public ProviderAdapter {
public:
    std::string protocol() const override { return "custom"; }
    AdapterResult build(const std::string& baseUrl, const std::string& apiKey,
                        const std::string& path, const std::string& body,
                        const HeaderList& clientHeaders, const Json& providerHeaders) override;
};

// Factory
ProviderAdapter* adapterFor(const std::string& protocol);

} // namespace agentlens
