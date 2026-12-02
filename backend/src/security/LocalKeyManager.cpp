#include "agentlens/security/LocalKeyManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/core/Logger.h"

namespace agentlens {

LocalKeyManager& LocalKeyManager::instance() {
    static LocalKeyManager inst;
    return inst;
}

Json LocalKeyManager::rowToJson(const Json& row) {
    Json k;
    k["id"] = row.value("id", "");
    k["projectId"] = row.value("project_id", "");
    k["name"] = row.value("name", "");
    k["keyMasked"] = row.value("key_masked", "");
    k["permissions"] = parseJsonOrDefault(row.value("permissions_json", "{}"), Json::object());
    k["modelBinding"] = row.value("model_binding", "");
    k["ruleBinding"] = row.value("rule_binding", "");
    k["enabled"] = row.value("enabled", 1) != 0;
    k["usageCount"] = row.value("usage_count", 0);
    k["lastUsedAt"] = row.value("last_used_at", "");
    k["createdAt"] = row.value("created_at", "");
    return k;
}

Json LocalKeyManager::listKeys(const std::string& projectId) {
    std::vector<Json> rows;
    if (projectId.empty())
        rows = DatabaseManager::instance().query("SELECT * FROM local_api_keys ORDER BY created_at ASC");
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM local_api_keys WHERE project_id=? OR project_id='' ORDER BY created_at ASC", {projectId});
    Json out = Json::array();
    for (const auto& r : rows) out.push_back(rowToJson(r));
    return out;
}

Json LocalKeyManager::getKey(const std::string& id) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM local_api_keys WHERE id=?", {id});
    if (row.is_null()) return Json();
    return rowToJson(row);
}

Json LocalKeyManager::createKey(const Json& input) {
    std::string id = input.value("id", generateId("lkey"));
    std::string plaintext = input.value("key", "");
    if (plaintext.empty()) {
        plaintext = "sk-agentlens-" + randomHex(16);
    }
    std::string hash = sha256Hex(plaintext);
    std::string masked = "sk-agentlens-****" + plaintext.substr(plaintext.size() > 4 ? plaintext.size() - 4 : 0);
    Json perms = input.value("permissions", Json::object());
    std::string now = iso8601Now();
    int rc = DatabaseManager::instance().execute(
        "INSERT INTO local_api_keys (id, project_id, name, key_masked, key_hash, permissions_json, "
        "model_binding, rule_binding, enabled, usage_count, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?)",
        {id, input.value("projectId", ""), input.value("name", "Local Key"), masked, hash,
         perms.dump(), input.value("modelBinding", ""), input.value("ruleBinding", ""),
         input.value("enabled", true) ? 1 : 0, 0, now});
    if (rc != 0) return Json();
    Json out = getKey(id);
    out["key"] = plaintext; // returned once
    return out;
}

Json LocalKeyManager::updateKey(const std::string& id, const Json& input) {
    Json ex = getKey(id);
    if (ex.is_null()) return Json();
    Json perms = input.contains("permissions") ? input["permissions"] : ex["permissions"];
    DatabaseManager::instance().execute(
        "UPDATE local_api_keys SET project_id=?, name=?, permissions_json=?, model_binding=?, "
        "rule_binding=?, enabled=? WHERE id=?",
        {input.value("projectId", ex.value("projectId", "")),
         input.value("name", ex.value("name", "")), perms.dump(),
         input.value("modelBinding", ex.value("modelBinding", "")),
         input.value("ruleBinding", ex.value("ruleBinding", "")),
         input.value("enabled", ex.value("enabled", true)) ? 1 : 0, id});
    return getKey(id);
}

bool LocalKeyManager::deleteKey(const std::string& id) {
    return DatabaseManager::instance().execute("DELETE FROM local_api_keys WHERE id=?", {id}) == 0;
}

bool LocalKeyManager::verify(const std::string& presentedKey, std::string& outKeyId,
                             std::string& outProjectId, std::string& outModelBinding,
                             std::string& outRuleBinding, std::string& outError) {
    if (presentedKey.empty()) { outError = "missing API key"; return false; }
    std::string hash = sha256Hex(presentedKey);
    auto row = DatabaseManager::instance().queryOne(
        "SELECT * FROM local_api_keys WHERE key_hash=?", {hash});
    if (row.is_null()) {
        outError = "invalid local API key";
        return false;
    }
    if (row.value("enabled", 1) == 0) {
        outError = "local API key disabled";
        return false;
    }
    outKeyId = row.value("id", "");
    outProjectId = row.value("project_id", "");
    outModelBinding = row.value("model_binding", "");
    outRuleBinding = row.value("rule_binding", "");
    DatabaseManager::instance().execute(
        "UPDATE local_api_keys SET usage_count = usage_count + 1, last_used_at=? WHERE id=?",
        {iso8601Now(), outKeyId});
    return true;
}

std::string LocalKeyManager::ensureDefaultKey() {
    auto row = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM local_api_keys");
    if (row.value("c", 0) > 0) return "";
    Json created = createKey({{"name", "Default Local Key"}, {"projectId", ""}});
    std::string key = created.value("key", "");
    Logger::instance().info("security", "Created default local API key");
    return key;
}

} // namespace agentlens
