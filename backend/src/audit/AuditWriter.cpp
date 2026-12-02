#include "agentlens/audit/AuditWriter.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"
#include "agentlens/core/Logger.h"

namespace agentlens {

AuditWriter& AuditWriter::instance() {
    static AuditWriter inst;
    return inst;
}

std::string AuditWriter::resolveActor(const std::string& token) {
    // Without a full session directory we treat an authenticated management
    // token as the "local" user; a missing token is still "local" because the
    // app defaults to single-user loopback mode.
    (void)token;
    return "local";
}

void AuditWriter::write(const std::string& actor, const std::string& action,
                        const std::string& resourceType, const std::string& resourceId,
                        const Json& detail, const std::string& result) {
    try {
        Json masked = SensitiveFilter::instance().maskJson(detail);
        masked = SensitiveFilter::instance().applyRules(masked, "log");
        std::string id = generateId("audit");
        int rc = DatabaseManager::instance().execute(
            "INSERT INTO audit_logs (id, actor, action, resource_type, resource_id, detail_json, "
            "result, created_at) VALUES (?,?,?,?,?,?,?,?)",
            {id, actor.empty() ? "local" : actor, action, resourceType, resourceId,
             masked.dump(), result, iso8601Now()});
        if (rc != 0) {
            Logger::instance().warn("audit", "failed to write audit log: " + action);
        }
    } catch (const std::exception& ex) {
        Logger::instance().warn("audit", std::string("audit write threw: ") + ex.what());
    } catch (...) {
        Logger::instance().warn("audit", "audit write threw unknown error");
    }
}

} // namespace agentlens
