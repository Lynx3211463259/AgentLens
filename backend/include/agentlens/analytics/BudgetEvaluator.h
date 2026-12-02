#pragma once
#include <string>
#include "agentlens/core/BackgroundService.h"
#include "agentlens/core/Scheduler.h"

namespace agentlens {

// Periodically evaluates budget rules against api_usage and emits deduped
// notifications. Evaluation is deliberately off the proxy hot path; persistResponse
// only marks a dirty flag via maybeEvaluate().
class BudgetEvaluator : public BackgroundService {
public:
    static BudgetEvaluator& instance();

    std::string name() const override { return "budget"; }
    void start() override;
    void stop() override;

    // Register the periodic tick with the scheduler. Safe to call once at init.
    void registerJobs();

    // Run one evaluation pass immediately (also used by tests and manual status).
    void evaluateNow();

    // Lightweight hint from the proxy path; coalesces evaluations.
    void maybeEvaluate();

private:
    BudgetEvaluator() = default;
    std::atomic<bool> pending_{false};
    int periodicJob_ = 0;
};

} // namespace agentlens
