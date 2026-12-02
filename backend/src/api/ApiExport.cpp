#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/core/AppPaths.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/core/Logger.h"
#include "agentlens/core/Scheduler.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/export/Exporter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace agentlens {
namespace api {

namespace {

Json rowToJob(const Json& row) {
    return Json{{"id", row.value("id", "")},
                {"status", row.value("status", "")},
                {"format", row.value("format", "")},
                {"filters", parseJsonOrDefault(row.value("filters_json", "{}"), Json::object())},
                {"options", parseJsonOrDefault(row.value("options_json", "{}"), Json::object())},
                {"fileName", row.value("file_name", "")},
                {"filePath", row.value("file_path", "")},
                {"total", row.value("total", 0)},
                {"done", row.value("done", 0)},
                {"failed", row.value("failed", 0)},
                {"error", row.value("error", "")},
                {"createdAt", row.value("created_at", "")},
                {"updatedAt", row.value("updated_at", "")}};
}

std::string exportDir() {
    return (fs::path(AppPaths::instance().dataDir()) / "exports").string();
}

void finishJob(const std::string& jobId, const std::string& status,
               int total, int done, int failed, const std::string& error,
               const std::string& fileName, const std::string& filePath) {
    DatabaseManager::instance().execute(
        "UPDATE export_jobs SET status=?, total=?, done=?, failed=?, error=?, "
        "file_name=?, file_path=?, updated_at=? WHERE id=?",
        {status, total, done, failed, error, fileName, filePath, iso8601Now(), jobId});
}

void runExportJob(const std::string& jobId, const Json& filters, const Json& opts,
                  const std::string& format) {
    try {
        DatabaseManager::instance().execute(
            "UPDATE export_jobs SET status='running', updated_at=? WHERE id=?",
            {iso8601Now(), jobId});
        Json ids = Exporter::instance().resolveRequests(filters);
        std::string content = Exporter::instance().serialize(ids, opts);

        std::error_code ec;
        fs::create_directories(exportDir(), ec);
        std::string fileName = jobId + "." + Exporter::fileExtension(format);
        std::string path = (fs::path(exportDir()) / fileName).string();
        {
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            if (!f) throw std::runtime_error("cannot open export file for writing");
            f << content;
        }
        finishJob(jobId, "done", (int)ids.size(), (int)ids.size(), 0, "", fileName, path);
        NotificationManager::instance().publish(
            "export", "normal", "Export ready",
            "Export " + jobId + " produced " + std::to_string(ids.size()) + " records",
            "export", jobId);
    } catch (const std::exception& ex) {
        Logger::instance().warn("export", "job " + jobId + " failed: " + ex.what());
        finishJob(jobId, "failed", 0, 0, 0, ex.what(), "", "");
        NotificationManager::instance().publish(
            "export", "high", "Export failed", std::string(ex.what()), "export", jobId);
    }
}

void sendFile(httplib::Response& res, const Json& row, int status) {
    std::string path = row.value("file_path", "");
    std::string fileName = row.value("file_name", "");
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        jsonError(res, 404, "Export file is no longer available");
        return;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string content = ss.str();
    std::string format = row.value("format", "jsonl");
    res.status = status;
    res.set_header("Content-Type", Exporter::contentType(format).c_str());
    res.set_header("Content-Disposition",
                   (std::string("attachment; filename=\"") + fileName + "\"").c_str());
    res.set_content(content, Exporter::contentType(format).c_str());
}

} // namespace

void registerExportRoutes(httplib::Server& svr) {
    svr.Post("/api/v1/export", [](const httplib::Request& req, httplib::Response& res) {
        if (!ConfigManager::instance().getBool("export.enabled", true)) {
            jsonError(res, 403, "Export is disabled in settings");
            return;
        }
        Json b = bodyJson(req);
        if (!b.is_object()) {
            jsonError(res, 400, "Request body must be a JSON object");
            return;
        }
        std::string format = b.value("format",
            ConfigManager::instance().getString("export.defaultFormat", "jsonl"));
        if (format != "jsonl" && format != "har") {
            jsonError(res, 400, "format must be 'jsonl' or 'har'");
            return;
        }
        Json filters = b.value("filters", Json::object());
        if (!filters.is_object()) {
            jsonError(res, 400, "filters must be a JSON object");
            return;
        }
        Json opts = Json::object();
        opts["format"] = format;
        opts["masking"] = b.value("masking",
            ConfigManager::instance().getBool("export.masking", true));
        opts["includeResponse"] = b.value("includeResponse",
            ConfigManager::instance().getBool("export.includeResponse", true));

        int maxRequests = ConfigManager::instance().getInt("export.maxRequests", 5000);
        if (maxRequests < 1) maxRequests = 1;
        if (maxRequests > 5000) maxRequests = 5000;
        if (filters.contains("limit")) {
            int wanted = filters.value("limit", maxRequests);
            if (wanted > maxRequests) {
                jsonError(res, 400, "limit exceeds export.maxRequests (" +
                                    std::to_string(maxRequests) + ")");
                return;
            }
        }
        filters["limit"] = maxRequests;

        Json ids = Exporter::instance().resolveRequests(filters);
        if (ids.empty()) {
            jsonError(res, 400, "No requests match the supplied filters");
            return;
        }

        std::string actor = AuditWriter::resolveActor(bearerToken(req));
        bool async = b.value("async", false) || ids.size() > 100;

        // Small exports are streamed back immediately; large ones are queued on
        // the managed scheduler and tracked in export_jobs.
        if (!async) {
            std::string content = Exporter::instance().serialize(ids, opts);
            std::string fileName = "agentlens-export." + Exporter::fileExtension(format);
            AuditWriter::instance().write(actor, AuditActions::ExportCreate, "export", "",
                                          Json{{"format", format}, {"count", ids.size()},
                                               {"async", false}});
            res.status = 200;
            res.set_header("Content-Disposition",
                           (std::string("attachment; filename=\"") + fileName + "\"").c_str());
            res.set_content(content, Exporter::contentType(format).c_str());
            return;
        }

        std::string jobId = generateId("export");
        std::string now = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO export_jobs (id, status, format, filters_json, options_json, "
            "total, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?)",
            {jobId, "queued", format, filters.dump(), opts.dump(), (int)ids.size(), now, now});
        AuditWriter::instance().write(actor, AuditActions::ExportCreate, "export", jobId,
                                      Json{{"format", format}, {"count", ids.size()},
                                           {"async", true}});
        if (Scheduler::instance().running()) {
            Scheduler::instance().submit([jobId, filters, opts, format]() {
                runExportJob(jobId, filters, opts, format);
            });
        } else {
            // Tests and embedded callers may not start the scheduler.
            runExportJob(jobId, filters, opts, format);
        }
        jsonOk(res, Json{{"jobId", jobId}, {"total", ids.size()}, {"async", true}}, 202);
    });

    svr.Get("/api/v1/export/jobs", [](const httplib::Request& req, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM export_jobs ORDER BY created_at DESC LIMIT ? OFFSET ?",
            {queryInt(req, "limit", 50), queryInt(req, "offset", 0)});
        Json items = Json::array();
        for (const auto& row : rows) items.push_back(rowToJob(row));
        jsonOk(res, Json{{"items", items}});
    });

    svr.Get(R"(/api/v1/export/jobs/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne(
            "SELECT * FROM export_jobs WHERE id=?", {req.matches[1]});
        if (row.is_null()) {
            jsonError(res, 404, "Export job not found");
            return;
        }
        jsonOk(res, rowToJob(row));
    });

    svr.Get(R"(/api/v1/export/download/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne(
            "SELECT * FROM export_jobs WHERE id=?", {req.matches[1]});
        if (row.is_null()) {
            jsonError(res, 404, "Export job not found");
            return;
        }
        if (row.value("status", "") != "done") {
            jsonError(res, 409, "Export is not ready");
            return;
        }
        sendFile(res, row, 200);
    });
}

} // namespace api
} // namespace agentlens
