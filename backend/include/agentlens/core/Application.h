#pragma once
#include <string>
#include <atomic>
#include <memory>

namespace agentlens {

// Top-level application lifecycle: initializes paths, logging, config, database,
// migrations, auth, proxy server. Owns graceful shutdown.
class Application {
public:
    static Application& instance();

    // Initialize everything except starting the server. Returns false + err on
    // fatal errors.
    bool initialize(std::string& err);

    // Start the proxy/management HTTP server on the configured host/port.
    bool startServer(std::string& err);

    void stopServer();

    // Blocking run loop (waits for shutdown signal). Used by main().
    void run();

    // Signal shutdown from anywhere (signal handler / API).
    void requestShutdown();
    bool shuttingDown() const { return shutdown_.load(); }

    // Accessors
    bool serverRunning() const;
    std::string bootstrapApiKey() const { return bootstrapApiKey_; }

private:
    Application() = default;
    std::atomic<bool> shutdown_{false};
    std::string bootstrapApiKey_;
    bool initialized_ = false;
};

} // namespace agentlens
