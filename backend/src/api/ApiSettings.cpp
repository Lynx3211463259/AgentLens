#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/AppPaths.h"
#include "agentlens/core/Logger.h"
#include "agentlens/security/Auth.h"
#include "agentlens/security/LocalKeyManager.h"
#include "agentlens/interceptor/InterceptionQueue.h"
#include "agentlens/mock/MockManager.h"
#include "agentlens/proxy/ProxyServer.h"
#include "agentlens/tracing/OtlpExporter.h"

namespace agentlens {
namespace api {

void registerSettingsRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/settings", [](const httplib::Request&, httplib::Response& res) {
        jsonOk(res, ConfigManager::instance().all());
    });

    svr.Put("/api/v1/settings", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.is_object()) {
            jsonError(res, 400, "Settings body must be a JSON object", "bad_request");
            return;
        }
        // Apply all top-level updates in one atomic save (avoids corrupting the
        // single config file via repeated rewrites).
        ConfigManager::instance().setMany(b);
        // A changed log location takes effect immediately (re-open the log file);
        // the backup location is read on demand by the backup endpoint.
        if (b.contains("paths") && b["paths"].is_object() && b["paths"].contains("logDir")) {
            Logger::instance().setLogDir(AppPaths::instance().effectiveLogDir());
        }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::SettingsUpdate, "settings", "", b);
        jsonOk(res, ConfigManager::instance().all());
    });

    svr.Put("/api/v1/settings/proxy", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        int port = b.value("port", ConfigManager::instance().proxyPort());
        std::string host = b.value("host", ConfigManager::instance().proxyHost());
        ConfigManager::instance().setProxy(port, host);
        jsonOk(res, Json{{"ok", true}, {"port", port}, {"host", host},
                         {"note", "Restart the application to rebind the proxy port."}});
    });

    // Runtime status snapshot
    svr.Get("/api/v1/settings/status", [](const httplib::Request&, httplib::Response& res) {
        Json out;
        out["requireAuth"] = Auth::instance().requireAuth();
        out["interceptionMode"] = interceptionModeToString(InterceptionQueue::instance().mode());
        out["pendingInterceptions"] = InterceptionQueue::instance().pendingCount();
        out["mockEnabled"] = MockManager::instance().enabled();
        out["proxyPort"] = ConfigManager::instance().proxyPort();
        out["activePort"] = ProxyServer::instance().port();
        out["portFallback"] = ProxyServer::instance().fallbackActive();
        out["dataDir"] = AppPaths::instance().dataDir();
        out["logLevel"] = (int)Logger::instance().level();
        Json otlp = OtlpExporter::instance().status();
        out["otlpEnabled"] = otlp.value("enabled", false);
        out["otlpQueued"] = otlp.value("queued", 0);
        out["otlpLastError"] = otlp.value("lastError", "");
        out["otlpLastExportAt"] = otlp.value("lastExportAt", "");
        jsonOk(res, out);
    });
}

} // namespace api
} // namespace agentlens
