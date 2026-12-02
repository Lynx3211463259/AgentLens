#pragma once
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <nlohmann/json.hpp>

struct sqlite3;

namespace agentlens {

using Json = nlohmann::json;

// Thin wrapper around one sqlite3 connection.
class DbConn {
public:
    explicit DbConn(sqlite3* db) : db_(db) {}
    ~DbConn();

    int execute(const std::string& sql, const std::vector<Json>& params = {});
    std::vector<Json> query(const std::string& sql, const std::vector<Json>& params = {});
    Json queryOne(const std::string& sql, const std::vector<Json>& params = {});
    int64_t lastInsertId();
    int changes();
    std::string lastError() const;
    sqlite3* raw() { return db_; }

    void begin();
    void commit();
    void rollback();

private:
    sqlite3* db_;
    std::string lastError_;
};

// Thread-safe connection pool over a single SQLite database (WAL mode).
// Callers acquire a connection, run their statements, then release.
class DatabaseManager {
public:
    static DatabaseManager& instance();

    bool open(const std::string& path, int poolSize = 4);
    void close();
    bool isOpen() const { return opened_; }
    const std::string& path() const { return path_; }

    // Convenience: acquire a connection for a scoped block.
    class Lease {
    public:
        Lease(DatabaseManager* mgr, std::unique_ptr<DbConn> conn)
            : mgr_(mgr), conn_(std::move(conn)) {}
        ~Lease();
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        DbConn* operator->() { return conn_.get(); }
        DbConn& operator*() { return *conn_; }
        DbConn* get() { return conn_.get(); }

    private:
        DatabaseManager* mgr_;
        std::unique_ptr<DbConn> conn_;
    };

    std::unique_ptr<Lease> acquire();

    // Scoped transaction on a leased connection.
    class Transaction {
    public:
        explicit Transaction(DatabaseManager& mgr);
        ~Transaction();
        DbConn* conn() { return lease_->get(); }
        void commit();
        void rollback();

    private:
        std::unique_ptr<Lease> lease_;
        bool done_ = false;
    };

    // Run a read query (acquires + releases automatically).
    std::vector<Json> query(const std::string& sql, const std::vector<Json>& params = {});
    Json queryOne(const std::string& sql, const std::vector<Json>& params = {});
    int execute(const std::string& sql, const std::vector<Json>& params = {});

    // Backup database to a destination file using SQLite online backup API.
    bool backupTo(const std::string& destPath, std::string& err);

    // Restore this database from a backup file using the same online backup API
    // (copies the source into the live database in place, preserving the open
    // connection pool). Callers should checkpoint first.
    bool restoreFrom(const std::string& srcPath, std::string& err);

    // Checkpoint WAL (used before backup / shutdown).
    void checkpoint();

private:
    DatabaseManager() = default;
    void releaseConn(std::unique_ptr<DbConn> conn);

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::vector<std::unique_ptr<DbConn>> free_;
    std::vector<sqlite3*> all_;
    std::string path_;
    bool opened_ = false;
    int poolSize_ = 4;
};

} // namespace agentlens
