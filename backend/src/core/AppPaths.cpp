#include "agentlens/core/AppPaths.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/StringUtil.h"

#include <filesystem>
#include <cstdlib>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace agentlens {

static std::string getEnv(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

static std::string exeDirectory() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0) {
        fs::path p(buf);
        return p.parent_path().string();
    }
#endif
    return fs::current_path().string();
}

AppPaths& AppPaths::instance() {
    static AppPaths inst;
    return inst;
}

void AppPaths::initialize() {
    exeDir_ = exeDirectory();

    // Portable mode: a "portable.txt" marker or a writable "data" dir next to exe.
    fs::path portableMarker = fs::path(exeDir_) / "portable.txt";
    fs::path portableData = fs::path(exeDir_) / "data";
    if (fs::exists(portableMarker)) {
        portable_ = true;
        dataDir_ = portableData.string();
    } else {
        std::string appdata = getEnv("APPDATA");
        if (appdata.empty()) appdata = exeDir_;
        dataDir_ = (fs::path(appdata) / "AgentLens").string();
    }

    dbPath_ = (fs::path(dataDir_) / "agentlens.db").string();
    logDir_ = (fs::path(dataDir_) / "logs").string();
    blobDir_ = (fs::path(dataDir_) / "blobs").string();
    backupDir_ = (fs::path(dataDir_) / "backups").string();
    configPath_ = (fs::path(dataDir_) / "config.json").string();

    // Web assets: prefer <exe>/web, fallback to source-relative for dev.
    fs::path web = fs::path(exeDir_) / "web";
    if (!fs::exists(web)) {
        fs::path devWeb = fs::path(exeDir_) / ".." / "frontend" / "dist";
        if (fs::exists(devWeb)) web = devWeb;
    }
    webDir_ = web.string();

    ensureDirs();
}

void AppPaths::ensureDirs() const {
    std::error_code ec;
    fs::create_directories(dataDir_, ec);
    fs::create_directories(logDir_, ec);
    fs::create_directories(blobDir_, ec);
    fs::create_directories(backupDir_, ec);
}

std::string AppPaths::effectiveLogDir() const {
    std::string v = ConfigManager::instance().getString("paths.logDir", "");
    if (v.empty()) v = logDir_;
    std::error_code ec;
    fs::create_directories(v, ec);
    return v;
}

std::string AppPaths::effectiveBackupDir() const {
    std::string v = ConfigManager::instance().getString("paths.backupDir", "");
    if (v.empty()) v = backupDir_;
    std::error_code ec;
    fs::create_directories(v, ec);
    return v;
}

std::string AppPaths::resolveBlobPath(const std::string& relative) const {
    fs::path p = fs::path(blobDir_) / relative;
    return p.string();
}

std::string AppPaths::newBlobPath(const std::string& ext) const {
    std::string name = randomHex(16) + (ext.empty() ? "" : "." + ext);
    // shard by first 2 chars to avoid huge directories
    std::string shard = name.substr(0, 2);
    std::error_code ec;
    fs::create_directories(fs::path(blobDir_) / shard, ec);
    return (fs::path(shard) / name).string();
}

} // namespace agentlens
