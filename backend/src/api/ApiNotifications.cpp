#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/events/NotificationManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

namespace agentlens {
namespace api {

static Json rowToNotification(const Json& r) {
    return Json{{"id", r.value("id", "")}, {"category", r.value("category", "system")},
                {"priority", r.value("priority", "normal")}, {"title", r.value("title", "")},
                {"body", r.value("body", "")}, {"relatedType", r.value("related_type", "")},
                {"relatedId", r.value("related_id", "")}, {"read", r.value("read", 0) != 0},
                {"createdAt", r.value("created_at", "")}};
}

void registerNotificationRoutes(httplib::Server& svr) {
    svr.Get("/api/v1/notifications", [](const httplib::Request& req, httplib::Response& res) {
        bool unreadOnly = queryBool(req, "unreadOnly", false);
        auto rows = DatabaseManager::instance().query(
            unreadOnly ? "SELECT * FROM notifications WHERE read=0 ORDER BY created_at DESC LIMIT ?"
                       : "SELECT * FROM notifications ORDER BY created_at DESC LIMIT ?",
            {queryInt(req, "limit", 100)});
        Json arr = Json::array();
        for (const auto& r : rows) arr.push_back(rowToNotification(r));
        auto unread = DatabaseManager::instance().queryOne(
            "SELECT COUNT(*) AS c FROM notifications WHERE read=0");
        jsonOk(res, Json{{"items", arr}, {"unread", unread.value("c", 0)}});
    });

    svr.Post("/api/v1/notifications", [](const httplib::Request& req, httplib::Response& res) {
        Json b = bodyJson(req);
        std::string id = NotificationManager::instance().publish(
            b.value("category", "system"), b.value("priority", "normal"),
            b.value("title", "Notification"), b.value("body", ""),
            b.value("relatedType", ""), b.value("relatedId", ""));
        jsonOk(res, Json{{"id", id}}, 201);
    });

    svr.Post(R"(/api/v1/notifications/([^/]+)/read)", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute("UPDATE notifications SET read=1 WHERE id=?", {req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Post("/api/v1/notifications/read-all", [](const httplib::Request&, httplib::Response& res) {
        DatabaseManager::instance().execute("UPDATE notifications SET read=1 WHERE read=0");
        jsonOk(res, Json{{"ok", true}});
    });

    svr.Delete(R"(/api/v1/notifications/([^/]+))", [](const httplib::Request& req, httplib::Response& res) {
        DatabaseManager::instance().execute("DELETE FROM notifications WHERE id=?", {req.matches[1]});
        jsonOk(res, Json{{"ok", true}});
    });
}

} // namespace api
} // namespace agentlens
