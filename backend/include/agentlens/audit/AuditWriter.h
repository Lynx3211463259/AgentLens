#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Canonical audit action names. Kept as constants so writers and the audit UI
// agree on values and filters.
namespace AuditActions {
    // Provider / model / key management
    inline const char* ProviderCreate = "provider.create";
    inline const char* ProviderUpdate = "provider.update";
    inline const char* ProviderDelete = "provider.delete";
    inline const char* ProviderTest = "provider.test";
    inline const char* ModelCreate = "model.create";
    inline const char* ModelUpdate = "model.update";
    inline const char* ModelDelete = "model.delete";
    inline const char* KeyCreate = "key.create";
    inline const char* KeyDelete = "key.delete";
    // Proxy / interception / mock
    inline const char* InterceptionDecide = "interception.decide";
    inline const char* InterceptionBatchDecide = "interception.batch_decide";
    inline const char* InterceptionCancel = "interception.cancel";
    inline const char* MockToggle = "mock.toggle";
    inline const char* MockUpdate = "mock.update";
    // Replay / experiments / testing
    inline const char* ReplayCreate = "replay.create";
    inline const char* ReplayBatch = "replay.batch";
    inline const char* ExperimentRun = "experiment.run";
    inline const char* ScenarioRun = "scenario.run";
    inline const char* StressRun = "stress.run";
    // Requests / data
    inline const char* RequestEdit = "request.edit";
    inline const char* RequestDelete = "request.delete";
    inline const char* RequestReplay = "request.replay";
    inline const char* ExportCreate = "export.create";
    // Rules / templates / prompts
    inline const char* RuleUpdate = "rule.update";
    inline const char* PromptUpdate = "prompt.update";
    inline const char* TemplateUpdate = "template.update";
    // System
    inline const char* SettingsUpdate = "settings.update";
    inline const char* StorageBackup = "storage.backup";
    inline const char* StorageRestore = "storage.restore";
    inline const char* StoragePurge = "storage.purge";
    inline const char* ScheduleCreate = "schedule.create";
    inline const char* ScheduleUpdate = "schedule.update";
    inline const char* ScheduleDelete = "schedule.delete";
    inline const char* SessionRegroup = "session.regroup";
} // namespace AuditActions

// Shared audit writer. Records a row in `audit_logs` with a masked detail
// payload. Never throws and never breaks the caller: a failed write is only
// logged as a warning. Callers must not pass secrets or raw bodies in `detail`.
class AuditWriter {
public:
    static AuditWriter& instance();

    // `actor` is the authenticated identity or "local" when auth is disabled.
    // `result` is "success" | "failure" | "error".
    void write(const std::string& actor, const std::string& action,
               const std::string& resourceType, const std::string& resourceId,
               const Json& detail, const std::string& result = "success");

    // Convenience: resolve actor from a bearer token / session and record.
    // Requires the httplib request for token extraction; provided as a free
    // helper in ApiUtil to avoid a heavy dependency here.
    static std::string resolveActor(const std::string& token);

private:
    AuditWriter() = default;
};

} // namespace agentlens
