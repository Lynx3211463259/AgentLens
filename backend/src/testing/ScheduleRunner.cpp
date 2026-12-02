#include "agentlens/testing/ScheduleRunner.h"
#include "agentlens/core/Logger.h"
#include "agentlens/core/Scheduler.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/replay/ReplayManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/testing/StressTester.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <sqlite3.h>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace agentlens {

namespace {

// Minimal 5-field cron parser: minute hour day-of-month month day-of-week.
// Supports *, */step, comma lists, numeric ranges and named months/weekdays.
struct CronField {
    std::set<int> values;
};

struct CronExpr {
    CronField minute;
    CronField hour;
    CronField dom;
    CronField month;
    CronField dow;
};

const char* kMonthNames[] = {"jan", "feb", "mar", "apr", "may", "jun",
                             "jul", "aug", "sep", "oct", "nov", "dec"};
const char* kDayNames[] = {"sun", "min", "tue", "wed", "thu", "fri", "sat"};

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

bool parseIntToken(const std::string& token, int& value) {
    if (token.empty()) return false;
    size_t i = 0;
    bool neg = false;
    if (token[i] == '-') { neg = true; ++i; }
    if (i >= token.size()) return false;
    long v = 0;
    for (; i < token.size(); ++i) {
        if (!std::isdigit((unsigned char)token[i])) return false;
        v = v * 10 + (token[i] - '0');
        if (v > 100000) return false;
    }
    value = neg ? -(int)v : (int)v;
    return true;
}

bool parseField(const std::string& textIn, int min, int max, const char* const* names,
                int nameCount, CronField& out) {
    std::string text = textIn;
    if (text.empty() || text == "?") text = "*";
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) {
        if (part.empty()) return false;
        std::string range = part;
        int step = 1;
        size_t slash = part.find('/');
        if (slash != std::string::npos) {
            range = part.substr(0, slash);
            if (!parseIntToken(part.substr(slash + 1), step) || step <= 0) return false;
        }
        int from = min, to = max;
        if (range == "*" || range.empty()) {
            // full range
        } else {
            size_t dash = range.find('-');
            if (dash != std::string::npos) {
                if (!parseIntToken(range.substr(0, dash), from) ||
                    !parseIntToken(range.substr(dash + 1), to)) return false;
            } else if (!parseIntToken(range, from)) {
                std::string lname = lower(range);
                bool found = false;
                for (int i = 0; names && i < nameCount; ++i) {
                    if (lname == names[i]) { from = to = i; found = true; break; }
                }
                if (!found) return false;
            } else {
                to = from;
            }
        }
        if (from < min) from = min;
        if (to > max) to = max;
        if (from > to) continue;
        for (int v = from; v <= to; v += step) out.values.insert(v);
    }
    return !out.values.empty();
}

bool parseCron(const std::string& expr, CronExpr& out) {
    std::stringstream ss(expr);
    std::vector<std::string> fields;
    std::string token;
    while (ss >> token) fields.push_back(token);
    if (fields.size() != 5) return false;
    return parseField(fields[0], 0, 59, nullptr, 0, out.minute) &&
           parseField(fields[1], 0, 23, nullptr, 0, out.hour) &&
           parseField(fields[2], 1, 31, nullptr, 0, out.dom) &&
           parseField(fields[3], 1, 12, kMonthNames, 12, out.month) &&
           parseField(fields[4], 0, 6, kDayNames, 7, out.dow);
}

bool dayMatches(const CronExpr& cron, const std::tm& t) {
    bool mon = cron.month.values.count(t.tm_mon + 1) > 0;
    int dow = (t.tm_wday + 6) % 7; // tm_wday Sunday=0, cron Sunday=0 with Monday=1
    // Standard cron: dom/dow OR when both are restricted.
    bool domRestricted = cron.dom.values.size() < 31;
    bool dowRestricted = cron.dow.values.size() < 7;
    bool dom = cron.dom.values.count(t.tm_mday) > 0;
    bool weekday = cron.dow.values.count(dow) > 0;
    if (!mon) return false;
    if (domRestricted && dowRestricted) return dom || weekday;
    if (domRestricted) return dom;
    if (dowRestricted) return weekday;
    return true;
}

std::tm utcTm(int64_t ms) {
    std::time_t t = (std::time_t)(ms / 1000);
    std::tm tmv{};
#ifdef _WIN32
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    return tmv;
}

int64_t tmToUtc(const std::tm& tmv) {
    std::tm t = tmv;
    t.tm_isdst = 0;
#ifdef _WIN32
    std::time_t tt = _mkgmtime(&t);
#else
    std::time_t tt = timegm(&t);
#endif
    if (tt < 0) return 0;
    return (int64_t)tt * 1000;
}

} // namespace

ScheduleRunner& ScheduleRunner::instance() {
    static ScheduleRunner inst;
    return inst;
}

std::string ScheduleRunner::name() const { return "schedule_runner"; }

void ScheduleRunner::start() {
    Logger::instance().info("scheduler", "ScheduleRunner started");
}

void ScheduleRunner::stop() {
    Logger::instance().info("scheduler", "ScheduleRunner stopped");
}

std::string ScheduleRunner::computeNextRun(const Json& schedule, int64_t fromMs) {
    int64_t start = parseIso8601(schedule.value("start_at", ""));
    int64_t stop = parseIso8601(schedule.value("stop_at", ""));
    int64_t base = fromMs > 0 ? fromMs : nowMillis();
    if (start > base) base = start;
    if (stop > 0 && base >= stop) return "";

    std::string cron = schedule.value("cron_expr", "");
    CronExpr parsed;
    if (!parseCron(cron, parsed)) {
        // One-shot schedule: use start_at verbatim.
        if (start <= 0 || start <= fromMs) return "";
        return iso8601(start);
    }
    // Search minute by minute for up to 4 years (covers leap-day schedules).
    const int64_t stepMs = 60 * 1000;
    const int64_t maxSteps = 4 * 366 * 24 * 60;
    for (int64_t i = 0; i < maxSteps; ++i) {
        int64_t candidate = base + stepMs * (i + 1);
        candidate = (candidate / stepMs) * stepMs;
        if (stop > 0 && candidate > stop) return "";
        std::tm tmv = utcTm(candidate);
        if (candidate / 60000 >= 0 &&
            parsed.minute.values.count(tmv.tm_min) > 0 &&
            parsed.hour.values.count(tmv.tm_hour) > 0 &&
            dayMatches(parsed, tmv)) {
            return iso8601(candidate);
        }
    }
    return "";
}

void ScheduleRunner::runDue(int64_t nowMs) {
    auto rows = DatabaseManager::instance().query(
        "SELECT * FROM schedules WHERE enabled=1 AND next_run_at<>'' AND next_run_at<=? "
        "ORDER BY next_run_at ASC",
        {iso8601(nowMs)});
    for (const auto& row : rows) {
        std::string id = row.value("id", "");
        std::string overlap = row.value("overlap_policy", "skip");
        if (overlap == "skip" || overlap.empty()) {
            auto active = DatabaseManager::instance().queryOne(
                "SELECT id FROM schedule_runs WHERE schedule_id=? AND status IN ('running','queued') LIMIT 1", {id});
            if (!active.is_null()) continue;
        }
        std::string next = computeNextRun(row, nowMs);
        DatabaseManager::instance().execute(
            "UPDATE schedules SET last_run_at=next_run_at, next_run_at=?, updated_at=? WHERE id=?",
            {next, iso8601Now(), id});
        Scheduler::instance().submit([this, id]() { executeNow(id); });
    }
}

Json ScheduleRunner::executeNow(const std::string& scheduleId) {
    auto row = DatabaseManager::instance().queryOne("SELECT * FROM schedules WHERE id=?", {scheduleId});
    if (row.is_null()) return {{"ok", false}, {"error", "schedule not found"}};

    std::string runId = generateId("schedrun");
    std::string started = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO schedule_runs (id,schedule_id,status,job_id,error,started_at,ended_at,result_json) "
        "VALUES (?,?,?,?,?,?,?,?)",
        {runId, scheduleId, "running", "", "", started, "", "{}"});

    std::string kind = row.value("kind", "replay");
    Json config = parseJsonOrDefault(row.value("config_json", "{}"), Json::object());
    Json result;
    std::string error;
    try {
        if (kind == "stress") {
            result = StressTester::instance().run(config);
        } else {
            Json opts = config;
            opts["name"] = row.value("name", "Scheduled replay");
            result = ReplayManager::instance().replayBatch(opts);
        }
        if (result.value("error", "").empty() == false) error = result.value("error", "");
    } catch (const std::exception& ex) {
        error = ex.what();
    }

    DatabaseManager::instance().execute(
        "UPDATE schedule_runs SET status=?, job_id=?, error=?, ended_at=?, result_json=? WHERE id=?",
        {error.empty() ? "completed" : "failed", result.value("jobId", ""), error,
         iso8601Now(), result.dump(), runId});
    if (!error.empty()) {
        NotificationManager::instance().publish("scheduler", "high",
            "Scheduled " + kind + " failed", error, "schedule", scheduleId);
    }
    return {{"ok", error.empty()}, {"runId", runId}, {"error", error}, {"result", result}};
}

Json ScheduleRunner::listRuns(const std::string& scheduleId, int limit) const {
    if (limit < 1) limit = 50;
    if (limit > 200) limit = 200;
    std::vector<Json> rows;
    if (scheduleId.empty())
        rows = DatabaseManager::instance().query(
            "SELECT * FROM schedule_runs ORDER BY started_at DESC LIMIT ?", {limit});
    else
        rows = DatabaseManager::instance().query(
            "SELECT * FROM schedule_runs WHERE schedule_id=? ORDER BY started_at DESC LIMIT ?",
            {scheduleId, limit});
    Json out = Json::array();
    for (const auto& r : rows) {
        Json result = parseJsonOrDefault(r.value("result_json", "{}"), Json::object());
        out.push_back({{"id", r.value("id", "")}, {"scheduleId", r.value("schedule_id", "")},
                       {"status", r.value("status", "")}, {"jobId", r.value("job_id", "")},
                       {"error", r.value("error", "")}, {"startedAt", r.value("started_at", "")},
                       {"endedAt", r.value("ended_at", "")}, {"result", result}});
    }
    return out;
}

} // namespace agentlens
