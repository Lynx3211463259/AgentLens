#pragma once
#include <string>

namespace agentlens {

// Resolves all runtime data locations. On Windows data lives under
// %APPDATA%/AgentLens (or a portable "data" folder next to the exe when
// portable mode is detected).
class AppPaths {
public:
    static AppPaths& instance();

    void initialize();
    const std::string& dataDir() const { return dataDir_; }
    const std::string& dbPath() const { return dbPath_; }
    const std::string& logDir() const { return logDir_; }
    const std::string& blobDir() const { return blobDir_; }
    const std::string& backupDir() const { return backupDir_; }
    const std::string& webDir() const { return webDir_; }
    const std::string& exeDir() const { return exeDir_; }
    const std::string& configPath() const { return configPath_; }
    bool portable() const { return portable_; }

    // Effective locations after applying user overrides from config
    // (paths.logDir / paths.backupDir). Empty override = built-in default.
    std::string effectiveLogDir() const;
    std::string effectiveBackupDir() const;

    std::string resolveBlobPath(const std::string& relative) const;
    std::string newBlobPath(const std::string& ext) const;
    void ensureDirs() const;

private:
    AppPaths() = default;
    std::string dataDir_, dbPath_, logDir_, blobDir_, backupDir_, webDir_, exeDir_, configPath_;
    bool portable_ = false;
};

} // namespace agentlens
