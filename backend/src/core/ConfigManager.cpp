#include "agentlens/core/ConfigManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/core/Logger.h"

#include <fstream>
#include <sstream>
#include <filesystem>

namespace agentlens {

namespace {

// Deep-merge `defaults` into `target` in place: any key present in defaults but
// missing in target is added (recursively for objects). Existing target values
// are preserved. This ensures newly-introduced config keys always materialise
// for users upgrading from an older config file.
void mergeDefaults(Json& target, const Json& defaults) {
    if (!target.is_object() || !defaults.is_object()) {
        if (target.is_null()) target = defaults;
        return;
    }
    for (auto it = defaults.begin(); it != defaults.end(); ++it) {
        if (!target.contains(it.key())) {
            target[it.key()] = it.value();
        } else if (it.value().is_object() && target[it.key()].is_object()) {
            mergeDefaults(target[it.key()], it.value());
        }
    }
}

Json defaultConfig() {
    return Json{
        {"proxy", {{"host", "127.0.0.1"}, {"port", 8080}, {"autoStart", false}}},
        {"paths", {{"logDir", ""}, {"backupDir", ""}}},
        {"network", {{"proxyUrl", ""}}},
        {"ui", {{"theme", "dark"}, {"fontSize", 13}, {"defaultPage", "dashboard"}}},
        {"capture", {{"mode", "all"}, {"maxBodyBytes", 16 * 1024 * 1024}}},
        {"security", {{"requireAuth", false}, {"maskSensitive", true}, {"allowRemote", false}}},
        {"interception", {{"mode", "auto"}, {"timeoutSeconds", 300}, {"timeoutPolicy", "release"}}},
        {"logging", {{"level", "info"}, {"maxBytes", 10485760}, {"maxFiles", 5}}},
        {"export", {{"enabled", true}, {"maxRequests", 5000}, {"includeResponse", true},
                    {"masking", true}, {"defaultFormat", "jsonl"}}},
        {"budget", {{"enabled", true}, {"checkIntervalSeconds", 30}}},
        {"health", {{"enabled", true}, {"failoverEnabled", true}, {"checkIntervalSeconds", 60},
                    {"failureThreshold", 3}, {"cooldownSeconds", 300}, {"maxProbesPerTick", 50}}},
        {"scheduler", {{"enabled", true}, {"workers", 2}, {"tickSeconds", 30}}},
        {"otlp", {{"enabled", false}, {"endpoint", ""}, {"headers", Json::object()},
                  {"serviceName", "agentlens"}, {"batchSize", 50},
                  {"flushIntervalSeconds", 5}, {"timeoutMs", 10000}, {"maxRetries", 5},
                  {"maskSensitive", true}, {"exportMocks", false}, {"exportReplays", false},
                  {"tlsVerify", true}}},
        {"masking", {{"enabled", true}, {"display", true}, {"log", true}, {"export", true}, {"storage", true}}},
        {"sessions", {{"enabled", true}, {"autoCreate", true}, {"header", "X-Session-Id"}}},
        {"mcp", {{"enabled", true}, {"captureJsonRpc", true}, {"routePrefix", "/mcp"}, {"sseReplay", false}}},
        // Context compaction mirrors cc-haha's auto-compact: the effective
        // window is contextWindow minus a summary reserve, and the threshold
        // sits one buffer below that. All values are token counts.
        {"compression", {
            {"enabled", true},
            {"autoCompact", true},
            {"maxOutputTokensForSummary", 20000},
            {"maxSummaryReserveFraction", 0.25},
            {"autoCompactBufferTokens", 13000},
            {"maxConsecutiveFailures", 3},
            {"maxKeptMessages", 8},
            {"contextWindowFallback", 200000},
        }},
    };
}

} // namespace

ConfigManager& ConfigManager::instance() {
    static ConfigManager inst;
    return inst;
}

void ConfigManager::load(const std::string& path) {
    std::lock_guard<std::mutex> lk(mu_);
    path_ = path;
    data_ = Json::object();
    std::ifstream f(path_, std::ios::binary);
    if (f) {
        std::stringstream ss;
        ss << f.rdbuf();
        Json parsed;
        if (tryParseJson(ss.str(), parsed) && parsed.is_object()) data_ = parsed;
        else Logger::instance().warn("config", "Config file invalid, using defaults");
    }
    // Deep-merge defaults so every known section/key exists.
    mergeDefaults(data_, defaultConfig());
}

void ConfigManager::save() {
    std::lock_guard<std::mutex> lk(mu_);
    if (path_.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path_).parent_path(), ec);
    // Write to a temp file then atomically replace to avoid corrupting the
    // single config file if the process is interrupted mid-write.
    std::string tmp = path_ + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << data_.dump(2);
    }
    std::filesystem::rename(tmp, path_, ec);
    if (ec) {
        // Fallback for platforms/filesystems where rename-over-existing fails.
        std::filesystem::remove(path_, ec);
        std::filesystem::rename(tmp, path_, ec);
    }
}

Json ConfigManager::get(const std::string& key, const Json& def) const {
    std::lock_guard<std::mutex> lk(mu_);
    Json out;
    if (jsonGetPath(data_, key, out)) return out;
    return def;
}

void ConfigManager::set(const std::string& key, const Json& value) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        jsonSetPath(data_, key, value);
    }
    save();
}

void ConfigManager::setMany(const Json& updates) {
    if (!updates.is_object()) return;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto it = updates.begin(); it != updates.end(); ++it) {
            jsonSetPath(data_, it.key(), it.value());
        }
    }
    save();
}

Json ConfigManager::all() const {
    std::lock_guard<std::mutex> lk(mu_);
    return data_;
}

int ConfigManager::proxyPort() const { return getInt("proxy.port", 8080); }
std::string ConfigManager::proxyHost() const { return getString("proxy.host", "127.0.0.1"); }

void ConfigManager::setProxy(int port, const std::string& host) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        data_["proxy"]["port"] = port;
        data_["proxy"]["host"] = host;
    }
    save();
}

std::string ConfigManager::getString(const std::string& key, const std::string& def) const {
    Json v = get(key);
    if (v.is_string()) return v.get<std::string>();
    return def;
}

int ConfigManager::getInt(const std::string& key, int def) const {
    Json v = get(key);
    if (v.is_number_integer()) return v.get<int>();
    if (v.is_string()) return (int)toInt64(v.get<std::string>(), def);
    return def;
}

bool ConfigManager::getBool(const std::string& key, bool def) const {
    Json v = get(key);
    if (v.is_boolean()) return v.get<bool>();
    return def;
}

double ConfigManager::getDouble(const std::string& key, double def) const {
    Json v = get(key);
    if (v.is_number()) return v.get<double>();
    return def;
}

} // namespace agentlens
