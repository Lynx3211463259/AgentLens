#include "agentlens/core/Logger.h"
#include "agentlens/utils/TimeUtil.h"

#include <filesystem>
#include <cstdio>
#include <iostream>

namespace fs = std::filesystem;

namespace agentlens {

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

void Logger::init(const std::string& logDir, LogLevel level, size_t maxBytes, int maxFiles) {
    std::lock_guard<std::mutex> lk(mu_);
    logDir_ = logDir;
    level_ = level;
    maxBytes_ = maxBytes;
    maxFiles_ = maxFiles;
    std::error_code ec;
    fs::create_directories(logDir_, ec);
    currentPath_ = (fs::path(logDir_) / "agentlens.log").string();
    file_.open(currentPath_, std::ios::app | std::ios::binary);
    written_ = 0;
    if (file_) {
        file_.seekp(0, std::ios::end);
        written_ = (size_t)file_.tellp();
    }
    initialized_ = true;
}

void Logger::setLogDir(const std::string& logDir) {
    std::lock_guard<std::mutex> lk(mu_);
    if (file_.is_open()) file_.close();
    logDir_ = logDir;
    std::error_code ec;
    fs::create_directories(logDir_, ec);
    currentPath_ = (fs::path(logDir_) / "agentlens.log").string();
    file_.open(currentPath_, std::ios::app | std::ios::binary);
    written_ = 0;
    if (file_) {
        file_.seekp(0, std::ios::end);
        written_ = (size_t)file_.tellp();
    }
}

void Logger::setLevel(LogLevel level) {
    std::lock_guard<std::mutex> lk(mu_);
    level_ = level;
}

std::string Logger::levelName(LogLevel l) const {
    switch (l) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warn: return "WARN";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Critical: return "CRIT";
    }
    return "INFO";
}

void Logger::rotateIfNeededLocked() {
    if (written_ < maxBytes_) return;
    if (file_.is_open()) file_.close();
    // shift agentlens.log.N
    for (int i = maxFiles_ - 1; i >= 1; --i) {
        std::string from = (fs::path(logDir_) / ("agentlens." + std::to_string(i) + ".log")).string();
        std::string to = (fs::path(logDir_) / ("agentlens." + std::to_string(i + 1) + ".log")).string();
        std::error_code ec;
        if (fs::exists(from, ec)) {
            fs::remove(to, ec);
            fs::rename(from, to, ec);
        }
    }
    std::string first = (fs::path(logDir_) / "agentlens.1.log").string();
    std::error_code ec;
    fs::remove(first, ec);
    fs::rename(currentPath_, first, ec);
    file_.open(currentPath_, std::ios::trunc | std::ios::binary);
    written_ = 0;
}

void Logger::log(LogLevel level, const std::string& component, const std::string& message) {
    std::lock_guard<std::mutex> lk(mu_);
    if (level < level_) return;
    std::string line = iso8601(nowMillis()) + " [" + levelName(level) + "] [" + component + "] " + message + "\n";
    if (file_.is_open()) {
        rotateIfNeededLocked();
        file_ << line;
        file_.flush();
        written_ += line.size();
    }
#ifdef _DEBUG
    std::cerr << line;
#else
    if (level >= LogLevel::Warn) std::cerr << line;
#endif
}

void Logger::shutdown() {
    std::lock_guard<std::mutex> lk(mu_);
    if (file_.is_open()) file_.close();
    initialized_ = false;
}

} // namespace agentlens
