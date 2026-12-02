#include "agentlens/utils/Uuid.h"
#include "agentlens/utils/StringUtil.h"

#include <atomic>
#include <chrono>
#include <cstdio>

namespace agentlens {

std::string generateUuid() {
    std::string h = randomHex(16);
    if (h.size() < 32) h.resize(32, '0');
    h[12] = '4';
    // variant
    int v = (h[16] >= '8' ? h[16] : (char)('8' + (h[16] - '0') % 4));
    h[16] = (char)v;
    std::string out;
    out.reserve(36);
    for (int i = 0; i < 32; ++i) {
        if (i == 8 || i == 12 || i == 16 || i == 20) out.push_back('-');
        out.push_back(h[i]);
    }
    return out;
}

std::string generateRequestId() {
    static std::atomic<uint64_t> counter{0};
    uint64_t c = ++counter;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%06llu", (unsigned long long)(c % 1000000));
    return "req_" + randomHex(6) + std::string(buf);
}

std::string generateTraceId() { return randomHex(16); }
std::string generateSpanId() { return randomHex(8); }

std::string generateId(const std::string& prefix) {
    return prefix + "_" + randomHex(8);
}

} // namespace agentlens
