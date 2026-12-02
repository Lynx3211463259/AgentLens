#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/RequestStore.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

static Json rowToProject(const Json& r) {
    return Json{{"id", r.value("id", "")}, {"name", r.value("name", "")},
                {"description", r.value("description", "")}, {"icon", r.value("icon", "")},
                {"color", r.value("color", "#3b82f6")}, {"archived", r.value("archived", 0) != 0},
                {"createdAt", r.value("created_at", "")}, {"updatedAt", r.value("updated_at", "")}};
}

void registerProjectRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/projects", [](const httplib::Request& req, httplib::Response& res) {
        bool includeArchived = queryBool(req, "includeArchived", false);
        auto rows = DatabaseManager::instance().query(
            includeArchived ? "SELECT * FROM projects ORDER BY created_at ASC"
                            : "SELECT * FROM projects WHERE archived=0 ORDER BY created_at ASC");
        Json arr = Json::array();
        for (const auto& r : rows) {
            Json p = rowToProject(r);
            auto cnt = DatabaseManager::instance().queryOne(
                "SELECT COUNT(*) AS c FROM requests WHERE project_id=?", {r.value("id", "")});
            p["requestCount"] = cnt.value("c", 0);
            arr.push_back(p);
        }
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/projects", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        if (!b.contains("name") || b["name"].get<std::string>().empty()) {
            jsonError(res, 400, "name is required", "validation_error");
            return;
        }
        std::string id = b.value("id", generateId("proj"));
        std::string now = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO projects (id, name, description, icon, color, archived, created_at, updated_at) "
            "VALUES (?,?,?,?,?,?,?,?)",
            {id, b["name"], b.value("description", ""), b.value("icon", ""),
             b.value("color", "#3b82f6"), 0, now, now});
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM projects WHERE id=?", {id});
        jsonOk(res, rowToProject(row), 201);
    });

    svr.Get(R"(/api/v1/projects/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM projects WHERE id=?", {id});
        if (row.is_null()) { jsonError(res, 404, "project not found", "not_found"); return; }
        jsonOk(res, rowToProject(row));
    });

    svr.Put(R"(/api/v1/projects/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        Json b = bodyJson(req);
        DatabaseManager::instance().execute(
            "UPDATE projects SET name=?, description=?, icon=?, color=?, archived=?, updated_at=? WHERE id=?",
            {b.value("name", "Project"), b.value("description", ""), b.value("icon", ""),
             b.value("color", "#3b82f6"), b.value("archived", false) ? 1 : 0, iso8601Now(), id});
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM projects WHERE id=?", {id});
        jsonOk(res, rowToProject(row));
    });

    svr.Delete(R"(/api/v1/projects/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        DatabaseManager::instance().execute("DELETE FROM projects WHERE id=?", {id});
        jsonOk(res, Json{{"ok", true}});
    });

    // Project settings
    svr.Get(R"(/api/v1/projects/([^/]+)/settings)", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        auto rows = DatabaseManager::instance().query(
            "SELECT key, value FROM project_settings WHERE project_id=?", {id});
        Json out = Json::object();
        for (const auto& r : rows) out[r.value("key", "")] = r.value("value", "");
        jsonOk(res, out);
    });

    svr.Put(R"(/api/v1/projects/([^/]+)/settings)", [](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1];
        Json b = bodyJson(req);
        for (auto it = b.begin(); it != b.end(); ++it) {
            std::string val = it.value().is_string() ? it.value().get<std::string>() : it.value().dump();
            DatabaseManager::instance().execute(
                "INSERT OR REPLACE INTO project_settings (project_id, key, value) VALUES (?,?,?)",
                {id, it.key(), val});
        }
        jsonOk(res, Json{{"ok", true}});
    });
}

} // namespace api
} // namespace agentlens
