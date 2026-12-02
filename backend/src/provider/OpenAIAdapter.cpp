#include "agentlens/provider/Adapter.h"
#include "agentlens/utils/StringUtil.h"

namespace agentlens {

static std::string joinUrl(const std::string& base, const std::string& path) {
    std::string b = base;
    while (!b.empty() && b.back() == '/') b.pop_back();
    std::string p = path;
    if (p.empty() || p[0] != '/') p = "/" + p;
    return b + p;
}

static void addProviderHeaders(HeaderList& out, const Json& providerHeaders) {
    if (providerHeaders.is_object()) {
        for (auto it = providerHeaders.begin(); it != providerHeaders.end(); ++it) {
            if (it.value().is_string()) out.emplace_back(it.key(), it.value().get<std::string>());
        }
    }
}

AdapterResult OpenAIAdapter::build(const std::string& baseUrl, const std::string& apiKey,
                                   const std::string& path, const std::string& body,
                                   const HeaderList& clientHeaders, const Json& providerHeaders) {
    AdapterResult r;
    r.protocol = "openai_chat";
    r.url = joinUrl(baseUrl, path);
    r.headers.emplace_back("Authorization", "Bearer " + apiKey);
    r.headers.emplace_back("Content-Type", "application/json");
    // Forward safe client headers (exclude auth, host, content-length)
    for (const auto& kv : clientHeaders) {
        std::string l = toLower(kv.first);
        if (l == "authorization" || l == "host" || l == "content-length" || l == "connection" ||
            l == "accept-encoding") continue;
        r.headers.push_back(kv);
    }
    addProviderHeaders(r.headers, providerHeaders);
    r.body = body;
    return r;
}

AdapterResult AnthropicAdapter::build(const std::string& baseUrl, const std::string& apiKey,
                                      const std::string& path, const std::string& body,
                                      const HeaderList& clientHeaders, const Json& providerHeaders) {
    AdapterResult r;
    r.protocol = "anthropic";
    // Anthropic base URLs are typically https://api.anthropic.com/v1
    r.url = joinUrl(baseUrl, path);
    r.headers.emplace_back("x-api-key", apiKey);
    r.headers.emplace_back("anthropic-version", "2023-06-01");
    r.headers.emplace_back("Content-Type", "application/json");
    for (const auto& kv : clientHeaders) {
        std::string l = toLower(kv.first);
        if (l == "authorization" || l == "x-api-key" || l == "host" || l == "content-length" ||
            l == "connection" || l == "accept-encoding") continue;
        r.headers.push_back(kv);
    }
    addProviderHeaders(r.headers, providerHeaders);
    r.body = body;
    return r;
}

AdapterResult GeminiAdapter::build(const std::string& baseUrl, const std::string& apiKey,
                                   const std::string& path, const std::string& body,
                                   const HeaderList& clientHeaders, const Json& providerHeaders) {
    AdapterResult r;
    r.protocol = "gemini";
    std::string p = path;
    if (p.find("/v1beta/") == std::string::npos && p.find("/v1/") == std::string::npos) {
        // If client used /v1/... convert to /v1beta/... as Gemini uses v1beta
        if (startsWith(p, "/v1/")) p = "/v1beta/" + p.substr(4);
    }
    r.url = joinUrl(baseUrl, p);
    r.headers.emplace_back("x-goog-api-key", apiKey);
    r.headers.emplace_back("Content-Type", "application/json");
    for (const auto& kv : clientHeaders) {
        std::string l = toLower(kv.first);
        if (l == "authorization" || l == "x-goog-api-key" || l == "host" || l == "content-length" ||
            l == "connection" || l == "accept-encoding") continue;
        r.headers.push_back(kv);
    }
    addProviderHeaders(r.headers, providerHeaders);
    r.body = body;
    return r;
}

AdapterResult CustomAdapter::build(const std::string& baseUrl, const std::string& apiKey,
                                   const std::string& path, const std::string& body,
                                   const HeaderList& clientHeaders, const Json& providerHeaders) {
    AdapterResult r;
    r.protocol = "custom";
    r.url = joinUrl(baseUrl, path);
    if (!apiKey.empty()) r.headers.emplace_back("Authorization", "Bearer " + apiKey);
    r.headers.emplace_back("Content-Type", "application/json");
    for (const auto& kv : clientHeaders) {
        std::string l = toLower(kv.first);
        if (l == "authorization" || l == "host" || l == "content-length" || l == "connection" ||
            l == "accept-encoding") continue;
        r.headers.push_back(kv);
    }
    addProviderHeaders(r.headers, providerHeaders);
    r.body = body;
    return r;
}

ProviderAdapter* adapterFor(const std::string& protocol) {
    static OpenAIAdapter openai;
    static AnthropicAdapter anthropic;
    static GeminiAdapter gemini;
    static CustomAdapter custom;
    if (protocol == "anthropic") return &anthropic;
    if (protocol == "gemini") return &gemini;
    if (protocol == "custom") return &custom;
    return &openai; // openai_chat, openai_responses share OpenAI auth
}

} // namespace agentlens
