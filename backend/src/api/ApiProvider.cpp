#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/security/LocalKeyManager.h"
#include "agentlens/network/UpstreamClient.h"

namespace agentlens {
namespace api {

void registerProviderRoutes(httplib::Server& svr) {
    // ---- Providers ----
    svr.Get("/api/v1/providers", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ProviderManager::instance().listProviders(queryStr(req, "projectId")));
    });

    svr.Post("/api/v1/providers", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.contains("baseUrl") || b["baseUrl"].get<std::string>().empty()) {
            jsonError(res, 400, "baseUrl is required", "validation_error");
            return;
        }
        Json p = ProviderManager::instance().createProvider(b);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ProviderCreate, "provider", p.value("id", ""),
            {{"name", b.value("name", "")}, {"baseUrl", b.value("baseUrl", "")}});
        jsonOk(res, p, 201);
    });

    svr.Get(R"(/api/v1/providers/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json p = ProviderManager::instance().getProvider(req.matches[1]);
        if (p.is_null()) { jsonError(res, 404, "provider not found", "not_found"); return; }
        jsonOk(res, p);
    });

    svr.Put(R"(/api/v1/providers/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json p = ProviderManager::instance().updateProvider(req.matches[1], bodyJson(req));
        if (p.is_null()) { jsonError(res, 404, "provider not found", "not_found"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ProviderUpdate, "provider", req.matches[1], bodyJson(req));
        jsonOk(res, p);
    });

    svr.Delete(R"(/api/v1/providers/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = ProviderManager::instance().deleteProvider(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ProviderDelete, "provider", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    svr.Put(R"(/api/v1/providers/([^/]+)/key)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string key = b.value("apiKey", "");
        bool ok = ProviderManager::instance().setProviderKey(req.matches[1], key);
        jsonOk(res, Json{{"ok", ok}});
    });

    svr.Post(R"(/api/v1/providers/([^/]+)/test)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        jsonOk(res, ProviderManager::instance().testConnection(req.matches[1], b.value("model", "")));
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ProviderTest, "provider", req.matches[1], Json::object());
    });

    // List remote models using an unsaved endpoint (the "获取模型" button).
    svr.Post("/api/v1/providers/models/list", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ProviderManager::instance().listRemoteModels(bodyJson(req)));
    });

    // Form-level connection test before a provider is saved.
    svr.Post("/api/v1/providers/test", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ProviderManager::instance().testConnection(bodyJson(req)));
    });

    // ---- Models ----
    svr.Get("/api/v1/models", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, ProviderManager::instance().listModels(queryStr(req, "providerId"),
                                                           queryStr(req, "projectId")));
    });

    svr.Post("/api/v1/models", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.contains("providerId") || !b.contains("modelId")) {
            jsonError(res, 400, "providerId and modelId are required", "validation_error");
            return;
        }
        Json m = ProviderManager::instance().createModel(b);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ModelCreate, "model", m.value("id", ""),
            {{"modelId", b.value("modelId", "")}, {"providerId", b.value("providerId", "")}});
        jsonOk(res, m, 201);
    });

    svr.Put(R"(/api/v1/models/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json m = ProviderManager::instance().updateModel(req.matches[1], bodyJson(req));
        if (m.is_null()) { jsonError(res, 404, "model not found", "not_found"); return; }
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ModelUpdate, "model", req.matches[1], bodyJson(req));
        jsonOk(res, m);
    });

    svr.Delete(R"(/api/v1/models/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = ProviderManager::instance().deleteModel(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::ModelDelete, "model", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    // ---- Local API keys ----
    svr.Get("/api/v1/keys", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, LocalKeyManager::instance().listKeys(queryStr(req, "projectId")));
    });

    svr.Post("/api/v1/keys", [](const httplib::Request& req, httplib::Response& res) {
        Json k = LocalKeyManager::instance().createKey(bodyJson(req));
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::KeyCreate, "key", k.value("id", ""), Json::object());
        jsonOk(res, k, 201);
    });

    svr.Put(R"(/api/v1/keys/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        jsonOk(res, LocalKeyManager::instance().updateKey(req.matches[1], bodyJson(req)));
    });

    svr.Delete(R"(/api/v1/keys/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = LocalKeyManager::instance().deleteKey(req.matches[1]);
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::KeyDelete, "key", req.matches[1], Json::object(),
            ok ? "success" : "failure");
        jsonOk(res, Json{{"ok", ok}});
    });

    // Ensure a default local key exists and return its plaintext (one-time).
    svr.Post("/api/v1/keys/ensure-default", [](const httplib::Request&, httplib::Response& res) {
        std::string k = LocalKeyManager::instance().ensureDefaultKey();
        jsonOk(res, Json{{"apiKey", k}});
    });
}

} // namespace api
} // namespace agentlens
