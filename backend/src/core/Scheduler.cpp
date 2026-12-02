#include "agentlens/core/Scheduler.h"
#include "agentlens/core/Logger.h"

namespace agentlens {

Scheduler& Scheduler::instance() {
    static Scheduler inst;
    return inst;
}

Scheduler::~Scheduler() { stop(); }

void Scheduler::start(int workers) {
    if (running_.exchange(true)) return;
    stopping_ = false;
    if (workers < 1) workers = 1;
    for (int i = 0; i < workers; ++i) workers_.emplace_back([this]() { workerLoop(); });
    ticker_ = std::thread([this]() { tickerLoop(); });
    Logger::instance().info("scheduler", "started (" + std::to_string(workers) + " workers)");
}

void Scheduler::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!running_.load() && workers_.empty() && !ticker_.joinable()) return;
        stopping_ = true;
    }
    cv_.notify_all();
    tickCv_.notify_all();

    // Stop registered services first (they may enqueue work).
    for (auto& svc : services_) {
        try { svc->stop(); }
        catch (const std::exception& ex) {
            Logger::instance().warn("scheduler", "service stop threw: " + std::string(ex.what()));
        }
    }

    for (auto& t : workers_) if (t.joinable()) t.join();
    workers_.clear();
    if (ticker_.joinable()) ticker_.join();
    running_.store(false);
    Logger::instance().info("scheduler", "stopped");
}

void Scheduler::registerService(std::shared_ptr<BackgroundService> svc) {
    if (!svc) return;
    services_.push_back(svc);
    if (running_.load()) {
        try { svc->start(); }
        catch (const std::exception& ex) {
            Logger::instance().warn("scheduler",
                "service start threw (" + svc->name() + "): " + std::string(ex.what()));
        }
    }
}

void Scheduler::submit(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (stopping_) return;
        tasks_.push(std::move(task));
    }
    cv_.notify_one();
}

int Scheduler::addPeriodicJob(const std::string& name, std::chrono::milliseconds interval, TickFn fn) {
    std::lock_guard<std::mutex> lk(mu_);
    PeriodicJob job;
    job.id = nextJobId_++;
    job.name = name;
    job.interval = interval;
    job.nextRun = std::chrono::steady_clock::now() + interval;
    job.fn = std::move(fn);
    periodic_.push_back(job);
    return job.id;
}

void Scheduler::workerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [this] { return stopping_ || !tasks_.empty(); });
            if (stopping_ && tasks_.empty()) return;
            if (tasks_.empty()) continue;
            task = std::move(tasks_.front());
            tasks_.pop();
        }
        try { task(); }
        catch (const std::exception& ex) {
            Logger::instance().warn("scheduler", "task threw: " + std::string(ex.what()));
        }
    }
}

void Scheduler::tickerLoop() {
    for (;;) {
        std::vector<TickFn> due;
        {
            std::unique_lock<std::mutex> lk(mu_);
            tickCv_.wait_for(lk, std::chrono::milliseconds(250), [this] { return stopping_; });
            if (stopping_) return;
            auto now = std::chrono::steady_clock::now();
            for (auto& job : periodic_) {
                if (now >= job.nextRun) {
                    job.nextRun = now + job.interval;
                    due.push_back(job.fn);
                }
            }
        }
        for (auto& fn : due) {
            // Run periodic callbacks on the worker pool so a slow job never
            // stalls the ticker or other jobs.
            submit(fn);
        }
    }
}

void Scheduler::tickOnce() {
    std::vector<TickFn> due;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& job : periodic_) due.push_back(job.fn);
    }
    for (auto& fn : due) fn();
}

} // namespace agentlens
