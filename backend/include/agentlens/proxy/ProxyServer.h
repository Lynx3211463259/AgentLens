#pragma once
#include <string>
#include <memory>
#include <thread>
#include <atomic>
#include "httplib.h"

namespace agentlens {

// Owns the cpp-httplib server. Serves three surfaces:
//   /v1/*        -> AI proxy (local API key auth, forwards upstream)
//   /api/v1/*    -> management API (management token auth)
//   everything else -> static Web UI (frontend/dist copied to release/web)
class ProxyServer {
public:
    static ProxyServer& instance();

    bool start(const std::string& host, int port, std::string& err);
    void stop();
    bool running() const { return running_.load(); }
    // Actual port currently bound (may differ from the configured port if the
    // configured one was in use and we fell back to an OS-assigned free port).
    int port() const { return port_; }
    // The port requested at startup (from config / CLI). Never changed by fallback.
    int configuredPort() const { return configuredPort_; }
    // True when the configured port was busy and a temporary fallback was used.
    bool fallbackActive() const { return fallbackActive_; }
    std::string host() const { return host_; }

private:
    ProxyServer() = default;

    // Handles proxy (/v1/*) requests inline and returns true if handled.
    bool handleProxy(const httplib::Request& req, httplib::Response& res);

    std::unique_ptr<httplib::Server> svr_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::string host_ = "127.0.0.1";
    int port_ = 8080;
    int configuredPort_ = 8080;
    bool fallbackActive_ = false;
};

} // namespace agentlens
