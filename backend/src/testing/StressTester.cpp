#include "agentlens/testing/StressTester.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/utils/TimeUtil.h"

#include <thread>
#include <mutex>
#include <vector>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace agentlens {

StressTester& StressTester::instance() {
    static StressTester inst;
    return inst;
}

Json StressTester::run(const Json& options) {
    std::string path = options.value("path", "/v1/chat/completions");
    std::string body = options.value("body", "{\"model\":\"mock\",\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}");
    std::string model = options.value("model", "");
    std::string providerId = options.value("providerId", "");
    int concurrency = options.value("concurrency", 4);
    int total = options.value("total", 20);
    bool useMock = options.value("useMock", true);
    if (concurrency < 1) concurrency = 1;
    if (concurrency > 64) concurrency = 64;
    if (total < 1) total = 1;
    if (total > 5000) total = 5000;

    std::atomic<int> next{0};
    std::atomic<int> success{0};
    std::atomic<int> failed{0};
    std::mutex latMu;
    std::vector<int64_t> latencies;
    latencies.reserve(total);
    std::mutex errMu;
    std::vector<std::string> errors;
    int64_t wallStart = nowMillis();

    auto worker = [&]() {
        while (true) {
            int idx = next.fetch_add(1);
            if (idx >= total) break;
            int64_t t0 = nowMillis();
            Json meta;
            ProxyEngine::ReplayOptions opts;
            opts.modelOverride = model;
            opts.providerIdOverride = providerId;
            opts.stream = false;
            opts.forceMock = useMock;
            ProxyResult res = ProxyEngine::instance().replay(path, body, opts, meta);
            int64_t dt = nowMillis() - t0;
            {
                std::lock_guard<std::mutex> lk(latMu);
                latencies.push_back(dt);
            }
            int sc = meta.value("statusCode", res.statusCode);
            bool ok = sc > 0 && sc < 400 && meta.value("error", "").empty();
            if (ok) success.fetch_add(1);
            else {
                failed.fetch_add(1);
                std::string e = meta.value("error", "");
                if (e.empty()) e = "status " + std::to_string(sc);
                std::lock_guard<std::mutex> lk(errMu);
                if (errors.size() < 20) errors.push_back(e);
            }
        }
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < concurrency; ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();

    int64_t wallEnd = nowMillis();

    std::sort(latencies.begin(), latencies.end());
    auto pct = [&](double p) -> int64_t {
        if (latencies.empty()) return 0;
        size_t idx = (size_t)std::floor(p * (latencies.size() - 1));
        return latencies[idx];
    };
    int64_t sum = 0;
    for (auto v : latencies) sum += v;
    double avg = latencies.empty() ? 0.0 : (double)sum / latencies.size();
    double wallSec = (wallEnd - wallStart) / 1000.0;
    if (wallSec <= 0) wallSec = 0.001;

    Json out;
    out["total"] = total;
    out["concurrency"] = concurrency;
    out["success"] = success.load();
    out["failed"] = failed.load();
    out["wallMs"] = wallEnd - wallStart;
    out["avgLatencyMs"] = (int64_t)avg;
    out["minLatencyMs"] = latencies.empty() ? 0 : latencies.front();
    out["maxLatencyMs"] = latencies.empty() ? 0 : latencies.back();
    out["p50"] = pct(0.50);
    out["p90"] = pct(0.90);
    out["p99"] = pct(0.99);
    out["throughputPerSec"] = (double)(success.load() + failed.load()) / wallSec;
    out["errors"] = errors;
    return out;
}

} // namespace agentlens
