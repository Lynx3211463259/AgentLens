#pragma once
#include <string>
#include <functional>
#include <memory>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <thread>
#include <atomic>
#include <chrono>
#include <nlohmann/json.hpp>
#include "agentlens/core/BackgroundService.h"

namespace agentlens {

using Json = nlohmann::json;

// Central managed lifecycle for background work:
//  - registers BackgroundService instances (health probe, OTLP exporter, budget
//    evaluator, schedule runner, ...) and starts/stops them in order.
//  - provides a small worker pool for one-off async tasks (batch replay, stress,
//    exports) so HTTP handlers can return a job id immediately.
//  - runs periodic "tick" jobs on a dedicated ticker thread.
//
// All threads are owned and joined in stop(). stop() must be called before the
// DatabaseManager is closed.
class Scheduler {
public:
    static Scheduler& instance();

    void start(int workers = 2);
    // Stops all services and joins every worker + ticker. Idempotent.
    void stop();

    void registerService(std::shared_ptr<BackgroundService> svc);

    // Submit a one-off task to the worker pool. Runs asynchronously.
    void submit(std::function<void()> task);

    // A periodic job invoked every `interval` by the ticker thread. The callback
    // runs on the worker pool (never on the ticker), so it may block.
    using TickFn = std::function<void()>;
    int addPeriodicJob(const std::string& name, std::chrono::milliseconds interval, TickFn fn);

    // Runs queued jobs immediately (used by tests to avoid wall-clock waits).
    void tickOnce();

    bool running() const { return running_.load(); }

private:
    Scheduler() = default;
    ~Scheduler();
    void workerLoop();
    void tickerLoop();

    struct PeriodicJob {
        int id;
        std::string name;
        std::chrono::milliseconds interval;
        std::chrono::steady_clock::time_point nextRun;
        TickFn fn;
    };

    std::vector<std::shared_ptr<BackgroundService>> services_;

    std::mutex mu_;
    std::condition_variable cv_;
    std::condition_variable tickCv_;
    std::queue<std::function<void()>> tasks_;
    std::vector<PeriodicJob> periodic_;
    std::vector<std::thread> workers_;
    std::thread ticker_;
    std::atomic<bool> running_{false};
    bool stopping_ = false;
    int nextJobId_ = 1;
};

} // namespace agentlens
