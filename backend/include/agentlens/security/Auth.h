#pragma once
#include <string>
#include <set>
#include <mutex>
#include <atomic>
#include <thread>
#include <memory>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Minimal local management API authentication. On startup a random token is
// generated and stored in memory; the Web UI obtains it via a one-time bootstrap
// (loopback-only) endpoint. Management routes require the token unless auth is
// disabled in config. Proxy routes (the AI API surface) use local API keys
// instead and do not require this token.
class Auth {
public:
    static Auth& instance();

    void initialize(bool requireAuth);
    bool requireAuth() const;

    std::string bootstrapToken() const;   // for UI bootstrap (same-origin only)
    std::string issueSession();            // returns a session token
    bool validate(const std::string& token) const;
    void revoke(const std::string& token);

private:
    Auth() = default;
    mutable std::mutex mu_;
    bool requireAuth_ = false;
    std::string bootstrap_;
    std::set<std::string> sessions_;
};

} // namespace agentlens
