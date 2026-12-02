#include "agentlens/utils/TimeUtil.h"

#include <chrono>
#include <ctime>
#include <cstdio>
#include <sstream>
#include <iomanip>

namespace agentlens {

int64_t nowMillis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

int64_t nowMicros() {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

std::string iso8601(int64_t ms) {
    std::time_t t = (std::time_t)(ms / 1000);
    int milli = (int)(ms % 1000);
    if (milli < 0) { milli += 1000; t -= 1; }
    std::tm tmv{};
#ifdef _WIN32
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                  tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec, milli);
    return std::string(buf);
}

std::string iso8601Now() { return iso8601(nowMillis()); }

std::string formatDuration(int64_t ms) {
    if (ms < 1000) return std::to_string(ms) + "ms";
    double s = ms / 1000.0;
    if (s < 60) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2fs", s);
        return buf;
    }
    int totalSec = (int)(ms / 1000);
    int h = totalSec / 3600, m = (totalSec % 3600) / 60, sec = totalSec % 60;
    char buf[64];
    if (h > 0) std::snprintf(buf, sizeof(buf), "%dh%dm%ds", h, m, sec);
    else std::snprintf(buf, sizeof(buf), "%dm%ds", m, sec);
    return buf;
}

int64_t parseIso8601(const std::string& s) {
    if (s.empty()) return 0;
    std::tm tmv{};
    int y = 0, mo = 1, d = 1, h = 0, mi = 0, se = 0, ms = 0;
    if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d.%d", &y, &mo, &d, &h, &mi, &se, &ms) >= 6) {
        tmv.tm_year = y - 1900; tmv.tm_mon = mo - 1; tmv.tm_mday = d;
        tmv.tm_hour = h; tmv.tm_min = mi; tmv.tm_sec = se;
#ifdef _WIN32
        std::time_t t = _mkgmtime(&tmv);
#else
        std::time_t t = timegm(&tmv);
#endif
        return (int64_t)t * 1000 + ms;
    }
    return 0;
}

std::string dateOnly(int64_t ms) {
    std::time_t t = (std::time_t)(ms / 1000);
    std::tm tmv{};
#ifdef _WIN32
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    return std::string(buf);
}

std::string startOfDayIso(int64_t ms) {
    return dateOnly(ms) + "T00:00:00.000Z";
}

} // namespace agentlens
