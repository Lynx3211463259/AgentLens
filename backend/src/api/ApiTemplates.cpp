#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

void registerTemplateRoutes(httplib::Server& svr) {
    // ---- Request templates ----
    svr.Get("/api/v1/templates/requests", [](const httplib::Request& req, httplib::Response& res) {
        std::string pid = queryStr(req, "projectId");
        auto rows = pid.empty()
            ? DatabaseManager::instance().query("SELECT * FROM request_templates ORDER BY created_at DESC")
            : DatabaseManager::instance().query(
                  "SELECT * FROM request_templates WHERE project_id=? OR project_id='' ORDER BY created_at DESC",
                  {pid});
        Json arr = Json::array();
        for (const auto& r : rows) {
            Json vars = parseJsonOrDefault(r.value("variables_json", "[]"), Json::array());
            arr.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                           {"name", r.value("name", "")}, {"category", r.value("category", "")},
                           {"body", r.value("body_text", "")}, {"variables", vars},
                           {"favorite", r.value("favorite", 0) != 0},
                           {"notes", r.value("notes", "")}, {"createdAt", r.value("created_at", "")}});
        }
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/templates/requests", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string id = b.value("id", generateId("rtpl"));
        DatabaseManager::instance().execute(
            "INSERT INTO request_templates (id, project_id, name, category, body_text, variables_json, "
            "favorite, notes, created_at) VALUES (?,?,?,?,?,?,?,?,?)",
            {id, b.value("projectId", ""), b.value("name", "Template"), b.value("category", ""),
             b.value("body", "{}"), b.value("variables", Json::array()).dump(),
             b.value("favorite", false) ? 1 : 0, b.value("notes", ""), iso8601Now()});
        jsonOk(res, Json{{"id", id}}, 201);
    });

    svr.Put(R"(/api/v1/templates/requests/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        DatabaseManager::instance().execute(
            "UPDATE request_templates SET name=?, category=?, body_text=?, variables_json=?, favorite=?, "
            "notes=? WHERE id=?",
            {b.value("name", "Template"), b.value("category", ""), b.value("body", "{}"),
             b.value("variables", Json::array()).dump(), b.value("favorite", false) ? 1 : 0,
             b.value("notes", ""), req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Delete(R"(/api/v1/templates/requests/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute("DELETE FROM request_templates WHERE id=?", {req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });

    // ---- Response templates ----
    svr.Get("/api/v1/templates/responses", [](const httplib::Request& req, httplib::Response& res) {
        std::string pid = queryStr(req, "projectId");
        auto rows = pid.empty()
            ? DatabaseManager::instance().query("SELECT * FROM response_templates ORDER BY created_at DESC")
            : DatabaseManager::instance().query(
                  "SELECT * FROM response_templates WHERE project_id=? OR project_id='' ORDER BY created_at DESC",
                  {pid});
        Json arr = Json::array();
        for (const auto& r : rows) {
            Json headers = parseJsonOrDefault(r.value("headers_json", "{}"), Json::object());
            arr.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                           {"name", r.value("name", "")}, {"kind", r.value("kind", "text")},
                           {"body", r.value("body_text", "")}, {"statusCode", r.value("status_code", 200)},
                           {"headers", headers}, {"notes", r.value("notes", "")},
                           {"createdAt", r.value("created_at", "")}});
        }
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/templates/responses", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string id = b.value("id", generateId("restpl"));
        DatabaseManager::instance().execute(
            "INSERT INTO response_templates (id, project_id, name, kind, body_text, status_code, "
            "headers_json, notes, created_at) VALUES (?,?,?,?,?,?,?,?,?)",
            {id, b.value("projectId", ""), b.value("name", "Response"), b.value("kind", "text"),
             b.value("body", ""), b.value("statusCode", 200),
             b.value("headers", Json::object()).dump(), b.value("notes", ""), iso8601Now()});
        jsonOk(res, Json{{"id", id}}, 201);
    });

    svr.Delete(R"(/api/v1/templates/responses/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute("DELETE FROM response_templates WHERE id=?", {req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });

    // ---- Prompts (library with versions) ----
    svr.Get("/api/v1/prompts", [](const httplib::Request& req, httplib::Response& res) {
        std::string pid = queryStr(req, "projectId");
        auto rows = pid.empty()
            ? DatabaseManager::instance().query("SELECT * FROM prompts ORDER BY created_at DESC")
            : DatabaseManager::instance().query(
                  "SELECT * FROM prompts WHERE project_id=? OR project_id='' ORDER BY created_at DESC", {pid});
        Json arr = Json::array();
        for (const auto& r : rows) {
            Json tags = parseJsonOrDefault(r.value("tags_json", "[]"), Json::array());
            arr.push_back({{"id", r.value("id", "")}, {"projectId", r.value("project_id", "")},
                           {"name", r.value("name", "")}, {"category", r.value("category", "")},
                           {"tags", tags}, {"favorite", r.value("favorite", 0) != 0},
                           {"notes", r.value("notes", "")},
                           {"currentVersion", r.value("current_version", 1)},
                           {"createdAt", r.value("created_at", "")}});
        }
        jsonOk(res, arr);
    });

    svr.Post("/api/v1/prompts", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string id = b.value("id", generateId("prompt"));
        std::string now = iso8601Now();
        DatabaseManager::instance().execute(
            "INSERT INTO prompts (id, project_id, name, category, tags_json, favorite, notes, "
            "current_version, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?)",
            {id, b.value("projectId", ""), b.value("name", "Prompt"), b.value("category", ""),
             b.value("tags", Json::array()).dump(), b.value("favorite", false) ? 1 : 0,
             b.value("notes", ""), 1, now, now});
        std::string content = b.value("content", "");
        if (!content.empty()) {
            DatabaseManager::instance().execute(
                "INSERT INTO prompt_versions (id, prompt_id, version_no, content, note, created_at) "
                "VALUES (?,?,?,?,?,?)",
                {generateId("pver"), id, 1, content, "initial", now});
        }
        jsonOk(res, Json{{"id", id}}, 201);
    });

    svr.Get(R"(/api/v1/prompts/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        auto row = DatabaseManager::instance().queryOne("SELECT * FROM prompts WHERE id=?", {req.matches[1]});
        if (row.is_null()) { jsonError(res, 404, "prompt not found", "not_found"); return; }
        Json p;
        p["id"] = row.value("id", "");
        p["name"] = row.value("name", "");
        p["category"] = row.value("category", "");
        p["currentVersion"] = row.value("current_version", 1);
        auto versions = DatabaseManager::instance().query(
            "SELECT * FROM prompt_versions WHERE prompt_id=? ORDER BY version_no ASC", {req.matches[1]});
        Json varr = Json::array();
        for (const auto& v : versions)
            varr.push_back({{"id", v.value("id", "")}, {"versionNo", v.value("version_no", 0)},
                            {"content", v.value("content", "")}, {"note", v.value("note", "")},
                            {"createdAt", v.value("created_at", "")}});
        p["versions"] = varr;
        jsonOk(res, p);
    });

    svr.Post(R"(/api/v1/prompts/([^/]+)/versions)", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        auto cnt = DatabaseManager::instance().queryOne(
            "SELECT COALESCE(MAX(version_no),0) AS m FROM prompt_versions WHERE prompt_id=?",
            {req.matches[1]});
        int v = cnt.value("m", 0) + 1;
        DatabaseManager::instance().execute(
            "INSERT INTO prompt_versions (id, prompt_id, version_no, content, note, created_at) "
            "VALUES (?,?,?,?,?,?)",
            {generateId("pver"), req.matches[1], v, b.value("content", ""),
             b.value("note", ""), iso8601Now()});
        DatabaseManager::instance().execute("UPDATE prompts SET current_version=?, updated_at=? WHERE id=?",
                                            {v, iso8601Now(), req.matches[1]});
        jsonOk(res, Json{{"versionNo", v}}, 201);
    });

    svr.Delete(R"(/api/v1/prompts/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute("DELETE FROM prompts WHERE id=?", {req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });
}

} // namespace api
} // namespace agentlens
