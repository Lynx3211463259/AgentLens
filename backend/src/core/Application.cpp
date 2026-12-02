#include "agentlens/core/Application.h"
#include "agentlens/core/AppPaths.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/core/Scheduler.h"
#include "agentlens/analytics/BudgetEvaluator.h"
#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/tracing/OtlpExporter.h"
#include "agentlens/testing/ScheduleRunner.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/security/Auth.h"
#include "agentlens/security/LocalKeyManager.h"
#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/proxy/ProxyServer.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"

#include <chrono>
#include <thread>

namespace agentlens {

Application& Application::instance() {
    static Application inst;
    return inst;
}

static LogLevel parseLogLevel(const std::string& s) {
    std::string l = toLower(s);
    if (l == "trace") return LogLevel::Trace;
    if (l == "debug") return LogLevel::Debug;
    if (l == "warn" || l == "warning") return LogLevel::Warn;
    if (l == "error") return LogLevel::Error;
    if (l == "critical") return LogLevel::Critical;
    return LogLevel::Info;
}

bool Application::initialize(std::string& err) {
    if (initialized_) return true;

    // 1. Paths
    AppPaths::instance().initialize();

    // 2. Config
    ConfigManager::instance().load(AppPaths::instance().configPath());

    // 3. Logging
    std::string level = ConfigManager::instance().getString("logging.level", "info");
    int maxBytes = ConfigManager::instance().getInt("logging.maxBytes", 10 * 1024 * 1024);
    int maxFiles = ConfigManager::instance().getInt("logging.maxFiles", 5);
    Logger::instance().init(AppPaths::instance().effectiveLogDir(), parseLogLevel(level),
                            (size_t)maxBytes, maxFiles);
    Logger::instance().info("app", "AgentLens starting (data dir: " + AppPaths::instance().dataDir() + ")");

    // 4. Database
    if (!DatabaseManager::instance().open(AppPaths::instance().dbPath(), 4)) {
        err = "Failed to open database at " + AppPaths::instance().dbPath();
        Logger::instance().error("app", err);
        return false;
    }
    Logger::instance().info("app", "Database opened: " + AppPaths::instance().dbPath());

    // 5. Migrations
    std::string migErr;
    if (!Migrations::run(migErr)) {
        err = "Database migration failed: " + migErr;
        Logger::instance().error("app", err);
        return false;
    }

    // 6. Auth
    bool requireAuth = ConfigManager::instance().getBool("security.requireAuth", false);
    Auth::instance().initialize(requireAuth);
    Logger::instance().info("app", std::string("Management auth: ") +
                            (requireAuth ? "enabled" : "disabled"));

    // 7. Interception mode from config
    std::string mode = ConfigManager::instance().getString("interception.mode", "auto");
    InterceptionQueue::instance().setMode(interceptionModeFromString(mode));
    MockManager::instance().setEnabled(mode == "mock");

    // 8. Ensure a default local API key exists so an agent can start immediately.
    bootstrapApiKey_ = LocalKeyManager::instance().ensureDefaultKey();
    if (!bootstrapApiKey_.empty()) {
        Logger::instance().info("app", "Default local API key ready (sk-agentlens-...)");
    }

    // 9. Start the managed background scheduler (services register into it).
    Scheduler::instance().start(2);
    BudgetEvaluator::instance().start();
    BudgetEvaluator::instance().registerJobs();
    HealthMonitor::instance().start();
    HealthMonitor::instance().registerJobs();
    if (ConfigManager::instance().getBool("otlp.enabled", false)) {
        OtlpExporter::instance().start();
    }
    ScheduleRunner::instance().start();
    if (ConfigManager::instance().getBool("scheduler.enabled", true)) {
        int tickSeconds = ConfigManager::instance().getInt("scheduler.tickSeconds", 30);
        if (tickSeconds < 5) tickSeconds = 5;
        Scheduler::instance().addPeriodicJob("schedules", std::chrono::seconds(tickSeconds), []() {
            ScheduleRunner::instance().runDue(nowMillis());
        });
    }

    initialized_ = true;
    return true;
}

bool Application::startServer(std::string& err) {
    std::string host = ConfigManager::instance().proxyHost();
    int port = ConfigManager::instance().proxyPort();
    if (!ProxyServer::instance().start(host, port, err)) {
        Logger::instance().error("app", err);
        return false;
    }
    int actual = ProxyServer::instance().port();
    if (actual != port) {
        Logger::instance().warn("app", "Configured port " + std::to_string(port) +
            " unavailable; serving on temporary port " + std::to_string(actual) +
            " (configured port preserved for next launch)");
    }
    Logger::instance().info("app", "Server started at http://" + host + ":" + std::to_string(actual));
    return true;
}

void Application::stopServer() {
    ProxyServer::instance().stop();
}

void Application::requestShutdown() {
    shutdown_.store(true);
}

bool Application::serverRunning() const {
    return ProxyServer::instance().running();
}

void Application::run() {
    while (!shutdown_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    Logger::instance().info("app", "Shutdown requested");
    // Graceful shutdown sequence
    InterceptionQueue::instance().cancelAll();
    stopServer();
    BudgetEvaluator::instance().stop();
    HealthMonitor::instance().stop();
    OtlpExporter::instance().stop();
    Scheduler::instance().stop();
    EventBus::instance().shutdown();
    DatabaseManager::instance().checkpoint();
    DatabaseManager::instance().close();
    Logger::instance().info("app", "AgentLens stopped");
    Logger::instance().shutdown();
}

} // namespace agentlens
