#pragma once
#include <string>
#include <mutex>
#include <fstream>
#include <memory>

namespace agentlens {

enum class LogLevel { Trace = 0, Debug, Info, Warn, Error, Critical };

// Thread-safe rotating file logger with sensitive-data masking applied by the
// caller (see SensitiveFilter). Rotates when file exceeds maxBytes.
class Logger {
public:
    static Logger& instance();

    void init(const std::string& logDir, LogLevel level = LogLevel::Info,
              size_t maxBytes = 10 * 1024 * 1024, int maxFiles = 5);
    // Re-open the log file in a new directory at runtime (used when the user
    // changes the log location from the settings page).
    void setLogDir(const std::string& logDir);
    void setLevel(LogLevel level);
    LogLevel level() const { return level_; }

    void log(LogLevel level, const std::string& component, const std::string& message);

    void trace(const std::string& c, const std::string& m) { log(LogLevel::Trace, c, m); }
    void debug(const std::string& c, const std::string& m) { log(LogLevel::Debug, c, m); }
    void info(const std::string& c, const std::string& m) { log(LogLevel::Info, c, m); }
    void warn(const std::string& c, const std::string& m) { log(LogLevel::Warn, c, m); }
    void error(const std::string& c, const std::string& m) { log(LogLevel::Error, c, m); }

    void shutdown();

private:
    Logger() = default;
    void rotateIfNeededLocked();
    std::string levelName(LogLevel l) const;

    std::mutex mu_;
    std::ofstream file_;
    std::string logDir_;
    std::string currentPath_;
    size_t maxBytes_ = 10 * 1024 * 1024;
    int maxFiles_ = 5;
    size_t written_ = 0;
    LogLevel level_ = LogLevel::Info;
    bool initialized_ = false;
};

} // namespace agentlens
