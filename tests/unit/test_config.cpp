#include <catch.hpp>
#include "agentlens/core/ConfigManager.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>
#include <fstream>

using namespace agentlens;
namespace fs = std::filesystem;

namespace {
std::string tempJson() {
    return (fs::temp_directory_path() / ("agentlens_cfg_" + generateId("cfg") + ".json")).string();
}
} // namespace

TEST_CASE("ConfigManager materialises deep defaults", "[config]") {
    std::string path = tempJson();
    ConfigManager::instance().load(path);
    REQUIRE(ConfigManager::instance().getInt("proxy.port", 0) == 8080);
    REQUIRE(ConfigManager::instance().getBool("security.maskSensitive", false) == true);
    REQUIRE(ConfigManager::instance().getString("interception.mode", "") == "auto");
    // A key not present in the file but in defaults is present after load.
    REQUIRE_FALSE(ConfigManager::instance().get("logging.level").is_null());
    fs::remove(path);
}

TEST_CASE("ConfigManager setMany persists atomically and merges new keys", "[config]") {
    std::string path = tempJson();
    ConfigManager::instance().load(path);

    Json updates{{"proxy", {{"port", 9090}, {"host", "127.0.0.1"}, {"autoStart", false}}}};
    ConfigManager::instance().setMany(updates);
    REQUIRE(ConfigManager::instance().getInt("proxy.port", 0) == 9090);
    REQUIRE(fs::exists(path));
    // No leftover temp file.
    REQUIRE_FALSE(fs::exists(path + ".tmp"));

    // Reload from disk reflects the change and keeps other defaults.
    ConfigManager::instance().load(path);
    REQUIRE(ConfigManager::instance().getInt("proxy.port", 0) == 9090);
    REQUIRE(ConfigManager::instance().getString("interception.mode", "") == "auto");

    fs::remove(path);
}

TEST_CASE("ConfigManager preserves existing values when merging defaults", "[config]") {
    std::string path = tempJson();
    {
        std::ofstream f(path);
        f << R"({"proxy":{"host":"0.0.0.0","port":7000}})";
    }
    ConfigManager::instance().load(path);
    REQUIRE(ConfigManager::instance().getInt("proxy.port", 0) == 7000);
    REQUIRE(ConfigManager::instance().getString("proxy.host", "") == "0.0.0.0");
    // autoStart was missing in the file but added from defaults.
    REQUIRE_FALSE(ConfigManager::instance().get("proxy.autoStart").is_null());
    fs::remove(path);
}
