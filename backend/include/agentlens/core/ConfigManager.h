#pragma once
#include <string>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Persistent application config stored as JSON next to the DB. Thread-safe.
// Secrets are stored separately (encrypted) and never in this file.
class ConfigManager {
public:
    static ConfigManager& instance();

    void load(const std::string& path);
    void save();
    void setPath(const std::string& path) { path_ = path; }

    Json get(const std::string& key, const Json& def = Json()) const;
    void set(const std::string& key, const Json& value);
    // Applies many top-level updates in-memory then performs a single atomic
    // save. Use this instead of repeated set() calls from the settings API.
    void setMany(const Json& updates);
    Json all() const;

    // Convenience accessors
    int proxyPort() const;
    std::string proxyHost() const;
    void setProxy(int port, const std::string& host);

    std::string getString(const std::string& key, const std::string& def = "") const;
    int getInt(const std::string& key, int def = 0) const;
    bool getBool(const std::string& key, bool def = false) const;
    double getDouble(const std::string& key, double def = 0.0) const;

private:
    ConfigManager() = default;
    mutable std::mutex mu_;
    Json data_ = Json::object();
    std::string path_;
};

} // namespace agentlens
