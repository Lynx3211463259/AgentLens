#include <sqlite3.h>
#include "agentlens/provider/ProviderManager.h"
#include "agentlens/provider/HealthMonitor.h"
#include "agentlens/provider/Adapter.h"
#include "agentlens/provider/ProtocolTransform.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/security/SecretManager.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/network/UpstreamClient.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"

#include <algorithm>
#include <set>

namespace agentlens {

ProviderManager& ProviderManager::instance() {
    static ProviderManager inst;
    return inst;
}

Json ProviderManager::rowToProvider(const Json& row) {
    Json p;
    p["id"] = row.value("id", "");
    p["projectId"] = row.value("project_id", "");
    p["name"] = row.value("name", "");
    p["category"] = row.value("category", "openai");
    p["protocol"] = row.value("protocol", "openai_chat");
    p["baseUrl"] = row.value("base_url", "");
    p["defaultModel"] = row.value("default_model", "");
    p["timeoutMs"] = row.value("timeout_ms", 60000);
    p["retries"] = row.value("retries", 0);
    p["retryIntervalMs"] = row.value("retry_interval_ms", 1000);
    p["headers"] = parseJsonOrDefault(row.value("headers_json", "{}"), Json::object());
    p["tlsVerify"] = row.value("tls_verify", 1) != 0;
    p["proxyUrl"] = row.value("proxy_url", "");
    p["enabled"] = row.value("enabled", 1) != 0;
    p["icon"] = row.value("icon", "");
    p["notes"] = row.value("notes", "");
    p["hasKey"] = !row.value("api_key_enc", "").empty();
    p["failoverGroup"] = row.value("failover_group", "");
    p["priority"] = row.value("priority", 100);
    p["networkMode"] = row.value("network_mode", "global");
    p["settings"] = parseJsonOrDefault(row.value("settings_json", "{}"), Json::object());
    p["settings"]["image"]["hasApiKey"] = !row.value("image_key_enc", "").empty();
    p["healthStatus"] = (row.contains("health_status") && row["health_status"].is_string())
                            ? row["health_status"].get<std::string>() : "unknown";
    p["createdAt"] = row.value("created_at", "");
    p["updatedAt"] = row.value("updated_at", "");
    return p;
}

Json ProviderManager::rowToModel(const Json& row) {
    Json m;
    m["id"] = row.value("id", "");
    m["providerId"] = row.value("provider_id", "");
    m["modelId"] = row.value("model_id", "");
    m["name"] = row.value("name", "");
    m["protocol"] = row.value("protocol", "openai_chat");
    m["type"] = row.value("type", "chat");
    m["notes"] = row.value("notes", "");
    m["settings"] = parseJsonOrDefault(row.value("settings_json", "{}"), Json::object());
    m["enabled"] = row.value("enabled", 1) != 0;
    m["contextLength"] = row.value("context_length", 0);
    m["maxOutput"] = row.value("max_output", 0);
    m["priceInput"] = row.value("price_input", 0.0);
    m["priceOutput"] = row.value("price_output", 0.0);
    m["priceCache"] = row.value("price_cache", 0.0);
    m["priceReasoning"] = row.value("price_reasoning", 0.0);
    m["currency"] = row.value("currency", "USD");
    m["priceUnit"] = row.value("price_unit", "per_1m_tokens");
    m["priceSource"] = row.value("price_source", "");
    m["priceUpdatedAt"] = row.value("price_updated_at", "");
    m["capabilities"] = parseJsonOrDefault(row.value("capabilities_json", "{}"), Json::object());
    m["isDefault"] = row.value("is_default", 0) != 0;
    m["createdAt"] = row.value("created_at", "");
    m["updatedAt"] = row.value("updated_at", "");
    return m;
}

Json ProviderManager::listProviders(const std::string& projectId) {
    auto& dbm = DatabaseManager::instance();
    std::vector<Json> rows;
    if (projectId.empty())
        rows = dbm.query("SELECT p.*, h.status AS health_status FROM providers p "
                         "LEFT JOIN provider_health h ON h.provider_id=p.id ORDER BY p.created_at ASC");
    else
        rows = dbm.query("SELECT p.*, h.status AS health_status FROM providers p "
                         "LEFT JOIN provider_health h ON h.provider_id=p.id "
                         "WHERE p.project_id = ? OR p.project_id = '' ORDER BY p.created_at ASC", {projectId});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(rowToProvider(r));
    return out;
}

Json ProviderManager::getProvider(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne(
        "SELECT p.*, h.status AS health_status FROM providers p "
        "LEFT JOIN provider_health h ON h.provider_id=p.id WHERE p.id = ?", {id});
    if (row.is_null() || !row.is_object()) return Json();
    return rowToProvider(row);
}

Json ProviderManager::createProvider(const Json& input) {
    std::string id = input.value("id", generateId("prov"));
    std::string now = iso8601Now();
    Json headers = input.value("headers", Json::object());
    Json settings = input.value("settings", Json::object());
    std::string apiKey = input.value("apiKey", "");
    std::string enc = apiKey.empty() ? "" : SecretManager::instance().encrypt(apiKey);
    std::string imageKey = settings.value("image", Json::object()).value("apiKey", "");
    std::string imageEnc = imageKey.empty() ? "" : SecretManager::instance().encrypt(imageKey);
    if (settings.contains("image")) settings["image"].erase("apiKey");

    DatabaseManager::instance().execute(
        "INSERT INTO providers (id, project_id, name, category, protocol, base_url, api_key_enc, "
        "default_model, timeout_ms, retries, retry_interval_ms, headers_json, tls_verify, proxy_url, "
        "enabled, icon, notes, failover_group, priority, network_mode, settings_json, image_key_enc, created_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, input.value("projectId", ""), input.value("name", "Provider"),
         input.value("category", "openai"), input.value("protocol", "openai_chat"),
         input.value("baseUrl", ""), enc, input.value("defaultModel", ""),
         input.value("timeoutMs", 60000), input.value("retries", 0),
         input.value("retryIntervalMs", 1000), headers.dump(),
         input.value("tlsVerify", true) ? 1 : 0, input.value("proxyUrl", ""),
         input.value("enabled", true) ? 1 : 0, input.value("icon", ""),
         input.value("notes", ""), input.value("failoverGroup", ""),
         input.value("priority", 100), input.value("networkMode", "global"),
         settings.dump(), imageEnc, now, now});

    if (!imageEnc.empty())
        DatabaseManager::instance().execute(
            "INSERT OR REPLACE INTO provider_credentials_metadata (provider_id, masked, storage, updated_at) "
            "VALUES (?,?,?,?)", {id + ":image", SecretManager::instance().mask(imageKey), "dpapi", now});
    if (!apiKey.empty()) {
        DatabaseManager::instance().execute(
            "INSERT OR REPLACE INTO provider_credentials_metadata (provider_id, masked, storage, updated_at) "
            "VALUES (?,?,?,?)",
            {id, SecretManager::instance().mask(apiKey), "dpapi", now});
    }
    Logger::instance().info("provider", "Created provider " + id);
    return getProvider(id);
}

Json ProviderManager::updateProvider(const std::string& id, const Json& input) {
    Json existing = getProvider(id);
    if (existing.is_null()) return Json();
    std::string now = iso8601Now();
    Json headers = input.contains("headers") ? input["headers"] : existing["headers"];
    Json settings = input.contains("settings") ? input["settings"] : existing["settings"];
    std::string imageKey = settings.value("image", Json::object()).value("apiKey", "");
    if (settings.contains("image")) settings["image"].erase("apiKey");
    DatabaseManager::instance().execute(
        "UPDATE providers SET project_id=?, name=?, category=?, protocol=?, base_url=?, default_model=?, "
        "timeout_ms=?, retries=?, retry_interval_ms=?, headers_json=?, tls_verify=?, proxy_url=?, "
        "enabled=?, icon=?, notes=?, failover_group=?, priority=?, network_mode=?, settings_json=?, updated_at=? WHERE id=?",
        {input.value("projectId", existing.value("projectId", "")),
         input.value("name", existing.value("name", "")),
         input.value("category", existing.value("category", "openai")),
         input.value("protocol", existing.value("protocol", "openai_chat")),
         input.value("baseUrl", existing.value("baseUrl", "")),
         input.value("defaultModel", existing.value("defaultModel", "")),
         input.value("timeoutMs", existing.value("timeoutMs", 60000)),
         input.value("retries", existing.value("retries", 0)),
         input.value("retryIntervalMs", existing.value("retryIntervalMs", 1000)),
         headers.dump(),
         input.value("tlsVerify", existing.value("tlsVerify", true)) ? 1 : 0,
         input.value("proxyUrl", existing.value("proxyUrl", "")),
         input.value("enabled", existing.value("enabled", true)) ? 1 : 0,
         input.value("icon", existing.value("icon", "")),
         input.value("notes", existing.value("notes", "")),
         input.value("failoverGroup", existing.value("failoverGroup", "")),
         input.value("priority", existing.value("priority", 100)),
         input.value("networkMode", existing.value("networkMode", "global")),
         settings.dump(), now, id});
    if (!imageKey.empty()) {
        DatabaseManager::instance().execute(
            "UPDATE providers SET image_key_enc=? WHERE id=?",
            {SecretManager::instance().encrypt(imageKey), id});
        DatabaseManager::instance().execute(
            "INSERT OR REPLACE INTO provider_credentials_metadata (provider_id, masked, storage, updated_at) "
            "VALUES (?,?,?,?)", {id + ":image", SecretManager::instance().mask(imageKey), "dpapi", now});
    }
    if (input.contains("apiKey") && input["apiKey"].is_string() && !input["apiKey"].get<std::string>().empty()) {
        setProviderKey(id, input["apiKey"].get<std::string>());
    }
    return getProvider(id);
}

bool ProviderManager::deleteProvider(const std::string& id) {
    bool ok = DatabaseManager::instance().execute("DELETE FROM providers WHERE id = ?", {id}) == SQLITE_OK;
    DatabaseManager::instance().execute("DELETE FROM provider_health WHERE provider_id=?", {id});
    return ok;
}

bool ProviderManager::setProviderKey(const std::string& id, const std::string& apiKey) {
    std::string enc = SecretManager::instance().encrypt(apiKey);
    if (enc.empty()) return false;
    int rc = DatabaseManager::instance().execute("UPDATE providers SET api_key_enc=?, updated_at=? WHERE id=?",
                                                  {enc, iso8601Now(), id});
    if (rc != 0) return false;
    DatabaseManager::instance().execute(
        "INSERT OR REPLACE INTO provider_credentials_metadata (provider_id, masked, storage, updated_at) VALUES (?,?,?,?)",
        {id, SecretManager::instance().mask(apiKey), "dpapi", iso8601Now()});
    return true;
}

bool ProviderManager::getDecryptedImageKey(const std::string& providerId, std::string& key) {
    auto row = DatabaseManager::instance().queryOne("SELECT image_key_enc FROM providers WHERE id=?", {providerId});
    if (row.is_null()) return false;
    std::string enc = row.value("image_key_enc", "");
    if (enc.empty()) return getDecryptedKey(providerId, key);
    key = SecretManager::instance().decrypt(enc);
    return !key.empty();
}

bool ProviderManager::getDecryptedKey(const std::string& providerId, std::string& key) {
    auto row = DatabaseManager::instance().queryOne("SELECT api_key_enc FROM providers WHERE id=?", {providerId});
    if (row.is_null()) return false;
    std::string enc = row.value("api_key_enc", "");
    if (enc.empty()) { key = ""; return true; }
    key = SecretManager::instance().decrypt(enc);
    return !key.empty();
}

Json ProviderManager::listModels(const std::string& providerId, const std::string& projectId) {
    auto& dbm = DatabaseManager::instance();
    std::vector<Json> rows;
    if (!providerId.empty())
        rows = dbm.query("SELECT * FROM models WHERE provider_id = ? ORDER BY created_at ASC", {providerId});
    else if (!projectId.empty())
        rows = dbm.query("SELECT m.* FROM models m JOIN providers p ON m.provider_id = p.id "
                         "WHERE p.project_id = ? OR p.project_id = '' ORDER BY m.created_at ASC", {projectId});
    else
        rows = dbm.query("SELECT * FROM models ORDER BY created_at ASC");
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(rowToModel(r));
    return out;
}

Json ProviderManager::getModel(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM models WHERE id = ?", {id});
    if (row.is_null() || !row.is_object()) return Json();
    return rowToModel(row);
}

Json ProviderManager::createModel(const Json& input) {
    std::string id = input.value("id", generateId("model"));
    std::string now = iso8601Now();
    Json caps = input.value("capabilities", Json::object());
    DatabaseManager::instance().execute(
        "INSERT INTO models (id, provider_id, model_id, name, protocol, type, notes, enabled, "
        "context_length, max_output, price_input, price_output, price_cache, price_reasoning, currency, "
        "price_unit, price_source, price_updated_at, capabilities_json, is_default, settings_json, created_at, updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id, input.value("providerId", ""), input.value("modelId", ""),
         input.value("name", input.value("modelId", "model")),
         input.value("protocol", "openai_chat"), input.value("type", "chat"),
         input.value("notes", ""), input.value("enabled", true) ? 1 : 0,
         input.value("contextLength", 0), input.value("maxOutput", 0),
         input.value("priceInput", 0.0), input.value("priceOutput", 0.0),
         input.value("priceCache", 0.0), input.value("priceReasoning", 0.0),
         input.value("currency", "USD"), input.value("priceUnit", "per_1m_tokens"),
         input.value("priceSource", ""), now, caps.dump(),
         input.value("isDefault", false) ? 1 : 0,
         input.value("settings", Json::object()).dump(), now, now});
    return getModel(id);
}

Json ProviderManager::updateModel(const std::string& id, const Json& input) {
    Json ex = getModel(id);
    if (ex.is_null()) return Json();
    std::string now = iso8601Now();
    Json caps = input.contains("capabilities") ? input["capabilities"] : ex["capabilities"];
    DatabaseManager::instance().execute(
        "UPDATE models SET provider_id=?, model_id=?, name=?, protocol=?, type=?, notes=?, enabled=?, "
        "context_length=?, max_output=?, price_input=?, price_output=?, price_cache=?, price_reasoning=?, "
        "currency=?, price_unit=?, capabilities_json=?, is_default=?, settings_json=?, updated_at=? WHERE id=?",
        {input.value("providerId", ex.value("providerId", "")),
         input.value("modelId", ex.value("modelId", "")),
         input.value("name", ex.value("name", "")),
         input.value("protocol", ex.value("protocol", "openai_chat")),
         input.value("type", ex.value("type", "chat")),
         input.value("notes", ex.value("notes", "")),
         input.value("enabled", ex.value("enabled", true)) ? 1 : 0,
         input.value("contextLength", ex.value("contextLength", 0)),
         input.value("maxOutput", ex.value("maxOutput", 0)),
         input.value("priceInput", ex.value("priceInput", 0.0)),
         input.value("priceOutput", ex.value("priceOutput", 0.0)),
         input.value("priceCache", ex.value("priceCache", 0.0)),
         input.value("priceReasoning", ex.value("priceReasoning", 0.0)),
         input.value("currency", ex.value("currency", "USD")),
         input.value("priceUnit", ex.value("priceUnit", "per_1m_tokens")),
         caps.dump(), input.value("isDefault", ex.value("isDefault", false)) ? 1 : 0,
         input.value("settings", ex.value("settings", Json::object())).dump(), now, id});
    return getModel(id);
}

bool ProviderManager::deleteModel(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM models WHERE id = ?", {id}) == SQLITE_OK;
}

bool ProviderManager::resolve(const std::string& modelName, const std::string& projectId,
                              ProviderRecord& outProvider, ModelRecord& outModel) {
    auto& dbm = DatabaseManager::instance();
    // 1. exact model_id match (prefer project scoped)
    Json mrow = dbm.queryOne(
        "SELECT m.* FROM models m JOIN providers p ON m.provider_id = p.id "
        "WHERE m.model_id = ? AND m.enabled = 1 AND (p.project_id = ? OR p.project_id = '') "
        "ORDER BY (p.project_id = ?) DESC LIMIT 1",
        {modelName, projectId, projectId});
    if (mrow.is_null() || !mrow.is_object()) {
        // 2. default model of any enabled provider (project scoped)
        mrow = dbm.queryOne(
            "SELECT m.* FROM models m JOIN providers p ON m.provider_id = p.id "
            "WHERE m.is_default = 1 AND m.enabled = 1 AND (p.project_id = ? OR p.project_id = '') "
            "ORDER BY (p.project_id = ?) DESC LIMIT 1",
            {projectId, projectId});
    }
    if (mrow.is_null() || !mrow.is_object()) {
        // 3. first enabled provider's first model
        mrow = dbm.queryOne(
            "SELECT m.* FROM models m JOIN providers p ON m.provider_id = p.id "
            "WHERE m.enabled = 1 AND p.enabled = 1 AND (p.project_id = ? OR p.project_id = '') "
            "ORDER BY m.created_at ASC LIMIT 1",
            {projectId});
    }
    if (mrow.is_null() || !mrow.is_object()) return false;
    Json m = rowToModel(mrow);
    outModel.id = m.value("id", "");
    outModel.providerId = m.value("providerId", "");
    outModel.modelId = m.value("modelId", "");
    outModel.name = m.value("name", "");
    outModel.protocol = m.value("protocol", "openai_chat");
    outModel.type = m.value("type", "chat");
    outModel.enabled = m.value("enabled", true);
    outModel.contextLength = m.value("contextLength", 0);
    outModel.maxOutput = m.value("maxOutput", 0);
    outModel.priceInput = m.value("priceInput", 0.0);
    outModel.priceOutput = m.value("priceOutput", 0.0);
    outModel.priceCache = m.value("priceCache", 0.0);
    outModel.priceReasoning = m.value("priceReasoning", 0.0);
    outModel.currency = m.value("currency", "USD");
    outModel.priceUnit = m.value("priceUnit", "per_1m_tokens");
    outModel.capabilities = m.value("capabilities", Json::object());
    outModel.settings = m.value("settings", Json::object());

    Json prow = dbm.queryOne("SELECT * FROM providers WHERE id = ?", {outModel.providerId});
    if (prow.is_null() || !prow.is_object()) return false;
    Json p = rowToProvider(prow);
    outProvider.id = p.value("id", "");
    outProvider.name = p.value("name", "");
    outProvider.protocol = p.value("protocol", "openai_chat");
    outProvider.baseUrl = p.value("baseUrl", "");
    outProvider.timeoutMs = p.value("timeoutMs", 60000);
    outProvider.retries = p.value("retries", 0);
    outProvider.retryIntervalMs = p.value("retryIntervalMs", 1000);
    outProvider.headers = p.value("headers", Json::object());
    outProvider.tlsVerify = p.value("tlsVerify", true);
    outProvider.proxyUrl = p.value("proxyUrl", "");
    outProvider.failoverGroup = p.value("failoverGroup", "");
    outProvider.priority = p.value("priority", 100);
    outProvider.networkMode = p.value("networkMode", "global");
    outProvider.settings = p.value("settings", Json::object());
    return true;
}

std::vector<std::pair<ProviderRecord, ModelRecord>> ProviderManager::resolveCandidates(
    const std::string& modelName, const std::string& projectId) {
    auto& dbm = DatabaseManager::instance();
    const std::string select =
        "SELECT m.*, p.id AS prov_id, p.name AS prov_name, p.protocol AS prov_protocol, "
        "p.base_url, p.timeout_ms, p.retries, p.retry_interval_ms, p.headers_json, "
        "p.tls_verify, p.proxy_url, p.failover_group, p.priority, p.network_mode, p.settings_json "
        "FROM models m JOIN providers p ON m.provider_id=p.id "
        "WHERE m.enabled=1 AND p.enabled=1 AND (p.project_id=? OR p.project_id='') ";
    auto rows = dbm.query(
        select + "AND (m.model_id=? OR m.name=?) "
        "ORDER BY (p.project_id=?) DESC, m.is_default DESC, p.priority ASC, p.id ASC",
        {projectId, modelName, modelName, projectId});
    if (rows.empty()) {
        rows = dbm.query(select +
            "ORDER BY m.is_default DESC, p.priority ASC, p.id ASC", {projectId});
    }
    std::vector<std::pair<ProviderRecord, ModelRecord>> out;
    for (const auto& r : rows) {
        ModelRecord model;
        model.id = r.value("id", "");
        model.providerId = r.value("provider_id", "");
        model.modelId = r.value("model_id", "");
        model.name = r.value("name", "");
        model.protocol = r.value("protocol", "openai_chat");
        model.priceInput = r.value("price_input", 0.0);
        model.priceOutput = r.value("price_output", 0.0);
        model.priceCache = r.value("price_cache", 0.0);
        model.priceReasoning = r.value("price_reasoning", 0.0);
        model.currency = r.value("currency", "USD");
        model.priceUnit = r.value("price_unit", "per_1m_tokens");
        model.settings = parseJsonOrDefault(r.value("settings_json", "{}"), Json::object());

        ProviderRecord provider;
        provider.id = r.value("prov_id", "");
        provider.name = r.value("prov_name", "");
        provider.protocol = r.value("prov_protocol", "openai_chat");
        provider.baseUrl = r.value("base_url", "");
        provider.timeoutMs = r.value("timeout_ms", 60000);
        provider.retries = r.value("retries", 0);
        provider.retryIntervalMs = r.value("retry_interval_ms", 1000);
        provider.headers = parseJsonOrDefault(r.value("headers_json", "{}"), Json::object());
        provider.tlsVerify = r.value("tls_verify", 1) != 0;
        provider.proxyUrl = r.value("proxy_url", "");
        provider.failoverGroup = r.value("failover_group", "");
        provider.priority = r.value("priority", 100);
        provider.networkMode = r.value("network_mode", "global");
        provider.settings = parseJsonOrDefault(r.value("settings_json", "{}"), Json::object());
        out.push_back({std::move(provider), std::move(model)});
    }
    if (!out.empty()) {
        const std::string primaryGroup = out.front().first.failoverGroup;
        std::stable_sort(out.begin(), out.end(), [&](const auto& a, const auto& b) {
            const auto& pa = a.first;
            const auto& pb = b.first;
            if (primaryGroup != pb.failoverGroup && pa.failoverGroup == primaryGroup) return true;
            if (primaryGroup != pa.failoverGroup && pb.failoverGroup == primaryGroup) return false;
            if (pa.priority != pb.priority) return pa.priority < pb.priority;
            return pa.id < pb.id;
        });
    }
    return out;
}

std::string ProviderManager::upstreamProtocolFor(const ProviderRecord& provider,
                                                 const ModelRecord& model) const {
    // The model-level "API format" setting wins, letting a single provider
    // expose several wire formats; otherwise fall back to the provider protocol.
    if (model.settings.is_object()) {
        std::string fmt = model.settings.value("apiFormat", "");
        if (!fmt.empty()) return fmt;
    }
    return provider.protocol.empty() ? "openai_chat" : provider.protocol;
}

ProviderManager::UpstreamSpec ProviderManager::buildUpstream(
    const ProviderRecord& provider, const ModelRecord& model,
    const std::string& path, const std::string& bodyText,
    const std::vector<std::pair<std::string, std::string>>& clientHeaders,
    const std::string& apiKey, const std::string& sourceProtocol) {
    UpstreamSpec spec;
    const std::string upProtocol = upstreamProtocolFor(provider, model);
    const std::string clientProtocol = sourceProtocol.empty()
                                           ? (model.protocol.empty() ? upProtocol : model.protocol)
                                           : sourceProtocol;

    // Model mapping: Claude Code routes requests to tiers (main / fable / haiku
    // / sonnet / opus). We detect the tier from the requested model string and
    // rewrite it to the real upstream id configured for that tier. Unset tiers
    // fall back to the model's own model id (the "main" model).
    std::string outModel = model.modelId;
    if (model.settings.is_object() && model.settings.contains("modelMapping") &&
        model.settings["modelMapping"].is_object()) {
        const Json& mapping = model.settings["modelMapping"];
        std::string requested;
        Json parsedReq;
        if (tryParseJson(bodyText, parsedReq) && parsedReq.is_object())
            requested = parsedReq.value("model", "");
        std::string reqLower = toLower(requested);
        std::string alias = "main";
        if (reqLower.find("opus") != std::string::npos) alias = "opus";
        else if (reqLower.find("haiku") != std::string::npos) alias = "haiku";
        else if (reqLower.find("sonnet") != std::string::npos) alias = "sonnet";
        else if (reqLower.find("fable") != std::string::npos) alias = "fable";
        auto pick = [&](const std::string& key) -> std::string {
            if (mapping.contains(key) && mapping[key].is_string()) {
                std::string v = mapping[key].get<std::string>();
                if (!v.empty()) return v;
            }
            return "";
        };
        std::string mapped = pick(alias);
        if (mapped.empty() && alias != "main") mapped = pick("main");
        if (!mapped.empty()) outModel = mapped;
    }

    // Translate the request body into the upstream wire format and merge the
    // model-level settings JSON into it.
    bool stream = false;
    Json parsed;
    if (tryParseJson(bodyText, parsed) && parsed.is_object()) stream = parsed.value("stream", false);
    std::string transformed = ProtocolTransform::toUpstream(
        clientProtocol, upProtocol, bodyText, outModel, stream, model.settings);

    // The adapter is chosen from the upstream family: openai_chat/azure use the
    // OpenAI adapter, gemini/vertex use the Gemini adapter (key handling), and
    // anthropic/bedrock use the Anthropic adapter (x-api-key). Path tweaks
    // (e.g. Gemini's /v1beta/ rewrite) come from the adapter.
    std::string adapterProtocol;
    std::string fam = ProtocolTransform::family(upProtocol);
    if (fam == "gemini") adapterProtocol = "gemini";
    else if (fam == "anthropic" || fam == "bedrock") adapterProtocol = "anthropic";
    else adapterProtocol = "openai_chat";

    // Gemini exposes model-specific generateContent paths; when translating from
    // Anthropic, rewrite the path so the upstream receives a valid Gemini call.
    std::string upPath = path;
    if (fam == "gemini" && (clientProtocol != upProtocol)) {
        upPath = "/v1beta/models/" + (outModel.empty() ? model.modelId : outModel) + ":generateContent";
        if (stream) upPath = "/v1beta/models/" + (outModel.empty() ? model.modelId : outModel) + ":streamGenerateContent?alt=sse";
    }

    ProviderAdapter* adapter = adapterFor(adapterProtocol);
    AdapterResult ar = adapter->build(provider.baseUrl, apiKey, upPath, transformed,
                                      clientHeaders, provider.headers);
    spec.url = ar.url;
    spec.method = "POST";
    spec.headers = ar.headers;
    spec.body = transformed;
    spec.protocol = upProtocol;
    spec.timeoutMs = provider.timeoutMs;
    spec.tlsVerify = provider.tlsVerify;

    // Apply model-level auth variable + beta header settings.
    if (model.settings.is_object()) {
        std::string authMode = model.settings.value("authMode", "");
        if (!authMode.empty()) {
            HeaderList h;
            for (const auto& kv : spec.headers) {
                std::string l = toLower(kv.first);
                if (l == "authorization" || l == "x-api-key") continue;
                h.push_back(kv);
            }
            if (authMode == "api_key") {
                h.emplace_back("x-api-key", apiKey);
            } else if (authMode == "bearer_clear_api_key") {
                h.emplace_back("Authorization", "Bearer " + apiKey);
            } else if (authMode == "both") {
                h.emplace_back("Authorization", "Bearer " + apiKey);
                h.emplace_back("x-api-key", apiKey);
            } else if (authMode == "dummy") {
                h.emplace_back("Authorization", "Bearer dummy");
                h.emplace_back("x-api-key", "dummy");
            } else { // bearer
                h.emplace_back("Authorization", "Bearer " + apiKey);
            }
            spec.headers = std::move(h);
        }
        if (model.settings.value("disableBetaHeaders", false)) {
            HeaderList h;
            for (const auto& kv : spec.headers)
                if (toLower(kv.first) != "anthropic-beta") h.push_back(kv);
            spec.headers = std::move(h);
        }
    }

    // Network mode: "direct" ignores the proxy, "manual" uses provider.proxyUrl,
    // "global" inherits the global network.proxyUrl setting.
    if (provider.networkMode == "direct") {
        spec.proxyUrl = "";
    } else if (provider.networkMode == "manual") {
        spec.proxyUrl = provider.proxyUrl;
    } else {
        spec.proxyUrl = ConfigManager::instance().getString("network.proxyUrl", provider.proxyUrl);
    }
    return spec;
}

Json ProviderManager::testConnection(const std::string& providerId, const std::string&) {
    Json p = getProvider(providerId);
    if (p.is_null()) return {{"ok", false}, {"message", "provider not found"}};
    std::string key;
    getDecryptedKey(providerId, key);
    std::string msg;
    int status = 0;
    bool ok = UpstreamClient::instance().testConnection(
        p.value("baseUrl", ""), key, p.value("protocol", "openai_chat"),
        p.value("timeoutMs", 10000), msg, status);
    if (ok) HealthMonitor::instance().recordSuccess(providerId);
    else HealthMonitor::instance().recordFailure(providerId, msg);
    return {{"ok", ok}, {"message", msg}, {"status", status}};
}

// List models available at an (unsaved) endpoint using the form's base URL,
// API key and protocol. Used by the "获取模型" button before a provider exists.
Json ProviderManager::listRemoteModels(const Json& input) {
    std::string baseUrl = input.value("baseUrl", "");
    std::string apiKey = input.value("apiKey", "");
    std::string protocol = input.value("protocol", "openai_chat");
    // A saved provider may supply the key if the form left it blank.
    std::string providerId = input.value("providerId", "");
    if (apiKey.empty() && !providerId.empty()) getDecryptedKey(providerId, apiKey);
    if (baseUrl.empty()) return {{"ok", false}, {"models", Json::array()}, {"message", "baseUrl is required"}};

    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    UpstreamRequest req;
    req.method = "GET";
    req.timeoutMs = input.value("timeoutMs", 15000);
    req.connectTimeoutMs = 8000;
    req.url = base + "/models";
    if (!apiKey.empty()) {
        if (protocol == "anthropic") {
            req.headers.push_back({"x-api-key", apiKey});
            req.headers.push_back({"anthropic-version", "2023-06-01"});
        } else if (protocol == "gemini" || protocol == "vertex") {
            req.headers.push_back({"x-goog-api-key", apiKey});
        } else {
            req.headers.push_back({"Authorization", "Bearer " + apiKey});
        }
    }
    req.headers.push_back({"Accept", "application/json"});
    UpstreamResponse r = UpstreamClient::instance().send(req);
    if (!r.error.empty()) return {{"ok", false}, {"models", Json::array()}, {"message", r.error}};

    Json models = Json::array();
    Json parsed;
    if (tryParseJson(r.body, parsed)) {
        Json arr = parsed.contains("data") && parsed["data"].is_array() ? parsed["data"]
                 : parsed.contains("models") && parsed["models"].is_array() ? parsed["models"]
                 : (parsed.is_array() ? parsed : Json::array());
        std::set<std::string> seen;
        for (const auto& it : arr) {
            std::string id;
            if (it.is_string()) id = it.get<std::string>();
            else if (it.is_object()) id = it.value("id", it.value("name", ""));
            // Gemini returns "models/gemini-..." names; trim the prefix.
            if (startsWith(id, "models/")) id = id.substr(7);
            if (!id.empty() && seen.insert(id).second) models.push_back(id);
        }
    }
    bool ok = r.statusCode >= 200 && r.statusCode < 300;
    Json out = {{"ok", ok}, {"models", models}, {"status", r.statusCode}};
    if (!ok) out["message"] = "HTTP " + std::to_string(r.statusCode) + ": " + truncate(r.body, 300);
    return out;
}

// Form-level connection test (before a provider is saved): uses the supplied
// base URL / key / protocol directly instead of a stored provider id.
Json ProviderManager::testConnection(const Json& input) {
    std::string baseUrl = input.value("baseUrl", "");
    std::string apiKey = input.value("apiKey", "");
    std::string protocol = input.value("protocol", "openai_chat");
    std::string providerId = input.value("providerId", "");
    if (apiKey.empty() && !providerId.empty()) getDecryptedKey(providerId, apiKey);
    if (baseUrl.empty()) return {{"ok", false}, {"message", "baseUrl is required"}};
    std::string msg;
    int status = 0;
    bool ok = UpstreamClient::instance().testConnection(
        baseUrl, apiKey, protocol, input.value("timeoutMs", 15000), msg, status);
    return {{"ok", ok}, {"message", msg}, {"status", status}};
}

} // namespace agentlens
