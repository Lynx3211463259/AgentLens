#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/core/Logger.h"

#include <sqlite3.h>
#include <cstring>

namespace agentlens {

// ---------------------------------------------------------------------------
// DbConn
// ---------------------------------------------------------------------------
DbConn::~DbConn() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

static void bindParams(sqlite3_stmt* stmt, const std::vector<Json>& params) {
    for (size_t i = 0; i < params.size(); ++i) {
        const Json& p = params[i];
        int idx = (int)i + 1;
        if (p.is_null()) {
            sqlite3_bind_null(stmt, idx);
        } else if (p.is_boolean()) {
            sqlite3_bind_int(stmt, idx, p.get<bool>() ? 1 : 0);
        } else if (p.is_number_integer()) {
            sqlite3_bind_int64(stmt, idx, p.get<int64_t>());
        } else if (p.is_number_float()) {
            sqlite3_bind_double(stmt, idx, p.get<double>());
        } else if (p.is_string()) {
            const std::string& s = p.get_ref<const std::string&>();
            sqlite3_bind_text(stmt, idx, s.c_str(), (int)s.size(), SQLITE_TRANSIENT);
        } else {
            std::string s = p.dump();
            sqlite3_bind_text(stmt, idx, s.c_str(), (int)s.size(), SQLITE_TRANSIENT);
        }
    }
}

static Json columnToJson(sqlite3_stmt* stmt, int col) {
    switch (sqlite3_column_type(stmt, col)) {
        case SQLITE_INTEGER:
            return Json((int64_t)sqlite3_column_int64(stmt, col));
        case SQLITE_FLOAT:
            return Json(sqlite3_column_double(stmt, col));
        case SQLITE_NULL:
            return Json(nullptr);
        case SQLITE_BLOB: {
            const void* b = sqlite3_column_blob(stmt, col);
            int n = sqlite3_column_bytes(stmt, col);
            return Json(std::string((const char*)b, n));
        }
        case SQLITE_TEXT:
        default: {
            const char* t = (const char*)sqlite3_column_text(stmt, col);
            int n = sqlite3_column_bytes(stmt, col);
            return Json(std::string(t ? t : "", (size_t)(t ? n : 0)));
        }
    }
}

int DbConn::execute(const std::string& sql, const std::vector<Json>& params) {
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, sql.c_str(), (int)sql.size(), &stmt, nullptr);
    if (rc != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db_);
        Logger::instance().error("db", "prepare failed: " + lastError_ + " | " + sql);
        return rc;
    }
    bindParams(stmt, params);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        lastError_ = sqlite3_errmsg(db_);
        Logger::instance().error("db", "exec failed: " + lastError_ + " | " + sql);
        sqlite3_finalize(stmt);
        return rc;
    }
    sqlite3_finalize(stmt);
    return SQLITE_OK;
}

std::vector<Json> DbConn::query(const std::string& sql, const std::vector<Json>& params) {
    std::vector<Json> rows;
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, sql.c_str(), (int)sql.size(), &stmt, nullptr);
    if (rc != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db_);
        Logger::instance().error("db", "prepare failed: " + lastError_ + " | " + sql);
        return rows;
    }
    bindParams(stmt, params);
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Json row = Json::object();
        int n = sqlite3_column_count(stmt);
        for (int i = 0; i < n; ++i) {
            const char* name = sqlite3_column_name(stmt, i);
            row[name ? name : ""] = columnToJson(stmt, i);
        }
        rows.push_back(std::move(row));
    }
    if (rc != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(db_);
        Logger::instance().error("db", "query step failed: " + lastError_);
    }
    sqlite3_finalize(stmt);
    return rows;
}

Json DbConn::queryOne(const std::string& sql, const std::vector<Json>& params) {
    auto rows = query(sql, params);
    if (rows.empty()) return Json();
    return rows[0];
}

int64_t DbConn::lastInsertId() { return sqlite3_last_insert_rowid(db_); }
int DbConn::changes() { return sqlite3_changes(db_); }
std::string DbConn::lastError() const { return lastError_; }

void DbConn::begin() { execute("BEGIN IMMEDIATE"); }
void DbConn::commit() { execute("COMMIT"); }
void DbConn::rollback() { execute("ROLLBACK"); }

// ---------------------------------------------------------------------------
// DatabaseManager
// ---------------------------------------------------------------------------
DatabaseManager& DatabaseManager::instance() {
    static DatabaseManager inst;
    return inst;
}

bool DatabaseManager::open(const std::string& path, int poolSize) {
    std::lock_guard<std::mutex> lk(mu_);
    if (opened_) return true;
    path_ = path;
    poolSize_ = poolSize < 1 ? 1 : poolSize;

    for (int i = 0; i < poolSize_; ++i) {
        sqlite3* db = nullptr;
        int rc = sqlite3_open_v2(path.c_str(), &db,
                                 SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                                 nullptr);
        if (rc != SQLITE_OK) {
            Logger::instance().error("db", std::string("open failed: ") + (db ? sqlite3_errmsg(db) : "?"));
            if (db) sqlite3_close(db);
            return false;
        }
        sqlite3_busy_timeout(db, 5000);
        sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
        sqlite3_exec(db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
        sqlite3_exec(db, "PRAGMA foreign_keys=ON;", nullptr, nullptr, nullptr);
        sqlite3_exec(db, "PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr);
        all_.push_back(db);
        free_.push_back(std::make_unique<DbConn>(db));
    }
    opened_ = true;
    Logger::instance().info("db", "Database opened: " + path + " (pool=" + std::to_string(poolSize_) + ")");
    return true;
}

void DatabaseManager::close() {
    std::lock_guard<std::mutex> lk(mu_);
    if (!opened_) return;
    free_.clear();
    all_.clear();
    opened_ = false;
}

void DatabaseManager::releaseConn(std::unique_ptr<DbConn> conn) {
    std::lock_guard<std::mutex> lk(mu_);
    free_.push_back(std::move(conn));
    cv_.notify_one();
}

std::unique_ptr<DatabaseManager::Lease> DatabaseManager::acquire() {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [this] { return !free_.empty() || !opened_; });
    if (!opened_) return nullptr;
    std::unique_ptr<DbConn> conn = std::move(free_.back());
    free_.pop_back();
    return std::make_unique<Lease>(this, std::move(conn));
}

DatabaseManager::Lease::~Lease() {
    if (conn_ && mgr_) mgr_->releaseConn(std::move(conn_));
}

DatabaseManager::Transaction::Transaction(DatabaseManager& mgr) {
    lease_ = mgr.acquire();
    if (lease_) lease_->get()->begin();
}

DatabaseManager::Transaction::~Transaction() {
    if (!done_ && lease_) lease_->get()->rollback();
}

void DatabaseManager::Transaction::commit() {
    if (lease_) { lease_->get()->commit(); done_ = true; }
}

void DatabaseManager::Transaction::rollback() {
    if (lease_) { lease_->get()->rollback(); done_ = true; }
}

std::vector<Json> DatabaseManager::query(const std::string& sql, const std::vector<Json>& params) {
    auto lease = acquire();
    if (!lease) return {};
    return lease->get()->query(sql, params);
}

Json DatabaseManager::queryOne(const std::string& sql, const std::vector<Json>& params) {
    auto lease = acquire();
    if (!lease) return Json();
    return lease->get()->queryOne(sql, params);
}

int DatabaseManager::execute(const std::string& sql, const std::vector<Json>& params) {
    auto lease = acquire();
    if (!lease) return -1;
    return lease->get()->execute(sql, params);
}

void DatabaseManager::checkpoint() {
    auto lease = acquire();
    if (lease) lease->get()->execute("PRAGMA wal_checkpoint(TRUNCATE);");
}

bool DatabaseManager::backupTo(const std::string& destPath, std::string& err) {
    auto lease = acquire();
    if (!lease) { err = "database not open"; return false; }
    sqlite3* dest = nullptr;
    int rc = sqlite3_open_v2(destPath.c_str(), &dest,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
        err = dest ? sqlite3_errmsg(dest) : "cannot open destination";
        if (dest) sqlite3_close(dest);
        return false;
    }
    sqlite3_backup* bk = sqlite3_backup_init(dest, "main", lease->get()->raw(), "main");
    if (!bk) {
        err = sqlite3_errmsg(dest);
        sqlite3_close(dest);
        return false;
    }
    sqlite3_backup_step(bk, -1);
    sqlite3_backup_finish(bk);
    sqlite3_close(dest);
    return true;
}

bool DatabaseManager::restoreFrom(const std::string& srcPath, std::string& err) {
    auto lease = acquire();
    if (!lease) { err = "database not open"; return false; }
    sqlite3* src = nullptr;
    int rc = sqlite3_open_v2(srcPath.c_str(), &src, SQLITE_OPEN_READONLY, nullptr);
    if (rc != SQLITE_OK) {
        err = src ? sqlite3_errmsg(src) : "cannot open backup file";
        if (src) sqlite3_close(src);
        return false;
    }
    // Copy from the backup file (source) into the live database (destination).
    sqlite3_backup* bk = sqlite3_backup_init(lease->get()->raw(), "main", src, "main");
    if (!bk) {
        err = sqlite3_errmsg(lease->get()->raw());
        sqlite3_close(src);
        return false;
    }
    rc = sqlite3_backup_step(bk, -1);
    sqlite3_backup_finish(bk);
    sqlite3_close(src);
    if (rc != SQLITE_DONE) {
        err = "restore incomplete (sqlite code " + std::to_string(rc) + ")";
        return false;
    }
    return true;
}

} // namespace agentlens
