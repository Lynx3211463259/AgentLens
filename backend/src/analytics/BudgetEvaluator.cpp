#include "agentlens/analytics/BudgetEvaluator.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"

#include <algorithm>

namespace agentlens {

BudgetEvaluator& BudgetEvaluator::instance() {
    static BudgetEvaluator inst;
    return inst;
}

void BudgetEvaluator::start() {
    pending_ = false;
}

void BudgetEvaluator::stop() {
    pending_ = false;
}

void BudgetEvaluator::registerJobs() {
    if (periodicJob_ != 0) return;
    int interval = ConfigManager::instance().getInt("budget.checkIntervalSeconds", 30);
    if (interval < 5) interval = 5;
    periodicJob_ = Scheduler::instance().addPeriodicJob(
        "budget", std::chrono::seconds(interval), [this]() {
            if (pending_.exchange(false) || ConfigManager::instance().getBool("budget.enabled", true)) {
                evaluateNow();
            }
        });
}

void BudgetEvaluator::maybeEvaluate() {
    // Coalesce hints; the periodic job does the actual DB work.
    pending_ = true;
}

namespace {

int64_t periodMs(const std::string& period) {
    int64_t unit = 3600 * 1000; // default 1h
    int n = 1;
    std::string p = period;
    if (!p.empty()) {
        char last = p.back();
        if (last == 'm' || last == 'h' || last == 'd') {
            n = std::max(1, std::atoi(p.substr(0, p.size() - 1).c_str()));
            if (last == 'm') unit = 60 * 1000;
            else if (last == 'h') unit = 3600 * 1000;
            else unit = 24 * 3600 * 1000;
        } else {
            n = std::max(1, std::atoi(p.c_str()));
            unit = 3600 * 1000;
        }
    }
    return n * unit;
}

double metricValue(const std::string& metric, const Json& row) {
    if (metric == "requests") return (double)row.value("c", 0);
    if (metric == "tokens") return (double)row.value("t", 0);
    if (metric == "latency") return (double)row.value("a", 0);
    return (double)row.value("cost", 0.0); // cost
}

} // namespace

void BudgetEvaluator::evaluateNow() {
    if (!DatabaseManager::instance().isOpen()) return;
    if (!ConfigManager::instance().getBool("budget.enabled", true)) return;

    auto rules = DatabaseManager::instance().query(
        "SELECT * FROM budget_rules WHERE enabled=1");
    if (rules.empty()) return;

    int64_t now = nowMillis();
    size_t evaluated = 0;
    for (const auto& rule : rules) {
        if (++evaluated > 500) break; // bounded pass
        std::string id = rule.value("id", "");
        std::string metric = rule.value("metric", "cost");
        std::string period = rule.value("period", "1h");
        int64_t window = periodMs(period);
        int64_t since = now - window;
        std::string sinceIso = iso8601(since);

        std::string scope = rule.value("scope", "global");
        std::string scopeId = rule.value("scope_id", "");
        std::string where = "created_at >= ?";
        std::vector<Json> params = {sinceIso};
        if (scope == "model" && !scopeId.empty()) {
            where += " AND model=?"; params.push_back(scopeId);
        } else if (scope == "provider" && !scopeId.empty()) {
            where += " AND provider_id=?"; params.push_back(scopeId);
        } else if (scope == "project" && !scopeId.empty()) {
            where += " AND project_id=?"; params.push_back(scopeId);
        }

        std::string select;
        if (metric == "requests") select = "SELECT COUNT(*) AS c";
        else if (metric == "tokens") select = "SELECT SUM(total_tokens) AS t";
        else if (metric == "latency") select = "SELECT AVG(latency_ms) AS a";
        else select = "SELECT SUM(cost) AS cost";
        // latency lives on requests; all other metrics are on api_usage.
        std::string table = (metric == "latency") ? "requests" : "api_usage";
        auto agg = DatabaseManager::instance().queryOne(
            select + " FROM " + table + " WHERE " + where, params);
        double value = metricValue(metric, agg);
        double threshold = rule.value("threshold", 0.0);
        if (threshold <= 0 || value < threshold) continue;

        std::string windowKey = std::to_string(since / window);
        auto state = DatabaseManager::instance().queryOne(
            "SELECT * FROM budget_alert_state WHERE rule_id=? AND window_key=?", {id, windowKey});
        int64_t cooldown = (int64_t)rule.value("cooldown_seconds", 3600) * 1000;
        if (!state.is_null()) {
            int64_t fired = parseIso8601(state.value("last_fired_at", ""));
            if (fired > 0 && now - fired < cooldown) continue;
        }
        DatabaseManager::instance().execute(
            "INSERT INTO budget_alert_state (rule_id, window_key, last_fired_at, muted_until) "
            "VALUES (?,?,?,?) ON CONFLICT(rule_id, window_key) DO UPDATE SET "
            "last_fired_at=excluded.last_fired_at, muted_until=excluded.muted_until",
            {id, windowKey, iso8601(now), iso8601(now + cooldown)});

        std::string title = "Budget exceeded: " + rule.value("name", id);
        std::string body = metric + " = " + std::to_string(value) + " (threshold " +
                           std::to_string(threshold) + ") in the last " + period;
        NotificationManager::instance().publishDeduped(
            "budget:" + id, (int)(cooldown / 1000), "budget", "high", title, body,
            "budget_rule", id);
        Logger::instance().info("budget", title + " — " + body);
    }
}

} // namespace agentlens
