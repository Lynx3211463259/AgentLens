#include "agentlens/core/Application.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/proxy/ProxyServer.h"

#include <iostream>
#include <string>
#include <csignal>
#include <atomic>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#ifndef AGENTLENS_VERSION
#define AGENTLENS_VERSION "1.1.0"
#endif

using namespace agentlens;

static std::atomic<bool> g_stop{false};

static void onSignal(int) {
    g_stop.store(true);
    Application::instance().requestShutdown();
}

#ifdef _WIN32
static BOOL WINAPI consoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
        g_stop.store(true);
        Application::instance().requestShutdown();
        return TRUE;
    }
    return FALSE;
}
#endif

static void openBrowser(const std::string& url) {
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    std::string cmd = "xdg-open " + url + " >/dev/null 2>&1 &";
    system(cmd.c_str());
#endif
}

static void printBanner(const std::string& url, const std::string& apiKey,
                        int configuredPort, bool fallback) {
    std::cout << "\n";
    std::cout << "  AgentLens " << AGENTLENS_VERSION
              << " - AI Agent API Inspector / Interceptor / Replay\n";
    std::cout << "  ------------------------------------------------------------\n";
    std::cout << "  Web UI   : " << url << "\n";
    std::cout << "  Proxy    : " << url << "/v1/...  (point your agent here)\n";
    if (fallback) {
        std::cout << "  NOTE     : configured port " << configuredPort
                  << " was in use; using a temporary free port for this session.\n";
        std::cout << "             The configured port is kept and will be retried on next start.\n";
    }
    if (!apiKey.empty())
        std::cout << "  Local key: " << apiKey << "\n";
    std::cout << "  Press Ctrl+C to stop.\n\n";
}

int main(int argc, char** argv) {
    bool noOpen = false;
    int portOverride = -1;
    std::string hostOverride;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--version" || a == "-v") {
            std::cout << "AgentLens " << AGENTLENS_VERSION << "\n";
            return 0;
        } else if (a == "--no-open") {
            noOpen = true;
        } else if (a == "--port" && i + 1 < argc) {
            try { portOverride = std::stoi(argv[++i]); } catch (...) {}
        } else if (a == "--host" && i + 1 < argc) {
            hostOverride = argv[++i];
        } else if (a == "--help" || a == "-h") {
            std::cout << "Usage: agentlens [--port N] [--host H] [--no-open] [--version]\n";
            return 0;
        }
    }

    std::string err;
    if (!Application::instance().initialize(err)) {
        std::cerr << "Initialization failed: " << err << "\n";
        return 1;
    }

    if (portOverride > 0)
        ConfigManager::instance().setProxy(portOverride,
            hostOverride.empty() ? ConfigManager::instance().proxyHost() : hostOverride);
    else if (!hostOverride.empty())
        ConfigManager::instance().setProxy(ConfigManager::instance().proxyPort(), hostOverride);

    if (!Application::instance().startServer(err)) {
        std::cerr << "Failed to start server: " << err << "\n";
        return 1;
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef _WIN32
    SetConsoleCtrlHandler(consoleHandler, TRUE);
#endif

    std::string host = ConfigManager::instance().proxyHost();
    int port = ProxyServer::instance().port();
    std::string url = "http://" + (host == "0.0.0.0" ? "127.0.0.1" : host) + ":" + std::to_string(port);
    printBanner(url, Application::instance().bootstrapApiKey(),
                ProxyServer::instance().configuredPort(), ProxyServer::instance().fallbackActive());

    if (!noOpen) openBrowser(url);

    Application::instance().run();
    return 0;
}
