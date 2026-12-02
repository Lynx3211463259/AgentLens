#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/audit/AuditWriter.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/core/AppPaths.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

namespace agentlens {
namespace api {

namespace fs = std::filesystem;

void registerStorageRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/storage/stats", [](const httplib::Request&, httplib::Response& res) {
        auto req = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM requests");
        auto resp = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM responses");
        auto usage = DatabaseManager::instance().queryOne("SELECT COUNT(*) AS c FROM api_usage");
        uintmax_t dbSize = 0;
        try {
            if (fs::exists(AppPaths::instance().dbPath()))
                dbSize = fs::file_size(AppPaths::instance().dbPath());
        } catch (...) {}
        Json out;
        out["requests"] = req.value("c", 0);
        out["responses"] = resp.value("c", 0);
        out["usageRecords"] = usage.value("c", 0);
        out["databaseBytes"] = (int64_t)dbSize;
        out["dbPath"] = AppPaths::instance().dbPath();
        out["dataDir"] = AppPaths::instance().dataDir();
        out["logDir"] = AppPaths::instance().effectiveLogDir();
        out["backupDir"] = AppPaths::instance().effectiveBackupDir();
        out["portable"] = AppPaths::instance().portable();
        jsonOk(res, out);
    });

    // Backup
    svr.Post("/api/v1/storage/backup", [](const httplib::Request& req, httplib::Response& res) {
        std::string dest = AppPaths::instance().effectiveBackupDir() + "/agentlens-" +
                           std::to_string(nowMillis()) + ".db";
        std::string err;
        DatabaseManager::instance().checkpoint();
        bool ok = DatabaseManager::instance().backupTo(dest, err);
        if (ok) {
            uintmax_t sz = 0;
            try { sz = fs::file_size(dest); } catch (...) {}
            DatabaseManager::instance().execute(
                "INSERT INTO backup_history (id, path, size_bytes, kind, encrypted, created_at) "
                "VALUES (?,?,?,?,?,?)",
                {generateId("backup"), dest, (int64_t)sz, "full", 0, iso8601Now()});
            AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
                AuditActions::StorageBackup, "backup", "", Json{{"path", dest}, {"sizeBytes", (int64_t)sz}});
            jsonOk(res, Json{{"ok", true}, {"path", dest}, {"sizeBytes", (int64_t)sz}});
        } else {
            jsonError(res, 500, "backup failed: " + err, "backup_error");
        }
    });

    svr.Get("/api/v1/storage/backups", [](const httplib::Request&, httplib::Response& res) {
        auto rows = DatabaseManager::instance().query(
            "SELECT * FROM backup_history ORDER BY created_at DESC LIMIT 50");
        Json arr = Json::array();
        for (const auto& r : rows)
            arr.push_back({{"id", r.value("id", "")}, {"path", r.value("path", "")},
                           {"sizeBytes", r.value("size_bytes", 0)}, {"kind", r.value("kind", "")},
                           {"createdAt", r.value("created_at", "")}});
        jsonOk(res, arr);
    });

    // Restore the live database from a backup file (in place). Accepts either a
    // { backupId } from backup_history or an explicit { path }. A fresh safety
    // backup of the current state is written before overwriting anything.
    svr.Post("/api/v1/storage/restore", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string src;
        std::string backupId = b.value("backupId", std::string());
        if (!backupId.empty()) {
            auto row = DatabaseManager::instance().queryOne(
                "SELECT path FROM backup_history WHERE id = ?", {backupId});
            if (row.is_null() || !row.contains("path")) {
                jsonError(res, 404, "backup not found", "not_found");
                return;
            }
            src = row.value("path", std::string());
        } else {
            src = b.value("path", std::string());
        }
        if (src.empty() || !fs::exists(src)) {
            jsonError(res, 400, "backup file not found: " + src, "validation_error");
            return;
        }

        // Snapshot the current database first so a bad restore is reversible.
        DatabaseManager::instance().checkpoint();
        std::string safety = AppPaths::instance().effectiveBackupDir() + "/pre-restore-" +
                             std::to_string(nowMillis()) + ".db";
        std::string err;
        if (!DatabaseManager::instance().backupTo(safety, err)) {
            jsonError(res, 500, "pre-restore backup failed: " + err, "restore_error");
            return;
        }

        if (!DatabaseManager::instance().restoreFrom(src, err)) {
            jsonError(res, 500, "restore failed: " + err, "restore_error");
            return;
        }
        DatabaseManager::instance().checkpoint();

        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::StorageRestore, "storage", backupId,
            Json{{"source", src}, {"safetyBackup", safety}});
        jsonOk(res, Json{{"ok", true}, {"restoredFrom", src}, {"safetyBackup", safety}});
    });

    // Purge all captured data (destructive; requires confirm flag)
    svr.Post("/api/v1/storage/purge", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.value("confirm", false)) {
            jsonError(res, 400, "purge requires { confirm: true }", "validation_error");
            return;
        }
        int n = RequestStore::instance().purgeAll();
        AuditWriter::instance().write(AuditWriter::resolveActor(bearerToken(req)),
            AuditActions::StoragePurge, "storage", "", Json{{"deleted", n}});
        jsonOk(res, Json{{"ok", true}, {"deleted", n}});
    });

    // Delete older than N days
    svr.Post("/api/v1/storage/prune", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        int days = b.value("days", 30);
        std::string cutoff = iso8601(nowMillis() - (int64_t)days * 24 * 3600 * 1000);
        int n = RequestStore::instance().deleteRequestsOlderThan(cutoff);
        jsonOk(res, Json{{"ok", true}, {"deleted", n}, {"cutoff", cutoff}});
    });
}

} // namespace api
} // namespace agentlens
