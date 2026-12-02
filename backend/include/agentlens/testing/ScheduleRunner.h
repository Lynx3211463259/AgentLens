#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "agentlens/core/BackgroundService.h"

namespace agentlens {

using Json = nlohmann::json;

// Periodic runner for persistent replay / stress schedules. It only enqueues
// work on the managed Scheduler worker pool; the HTTP thread is never blocked.
class ScheduleRunner : public BackgroundService {
public:
    static ScheduleRunner& instance();

    std::string name() const override;
    void start() override;
    void stop() override;

    // Recompute next_run_at from cron_expr (or one-shot start_at) using UTC.
    // Returns an empty string when no future run exists.
    static std::string computeNextRun(const Json& schedule, int64_t fromMs);

    // Enqueue all schedules due at now. Used by the periodic tick and by tests.
    void runDue(int64_t nowMs);

    // Execute one schedule directly and record a schedule_runs row.
    Json executeNow(const std::string& scheduleId);

    // List runs for a schedule (or all schedules when id is empty).
    Json listRuns(const std::string& scheduleId, int limit) const;

private:
    ScheduleRunner() = default;
};

} // namespace agentlens
