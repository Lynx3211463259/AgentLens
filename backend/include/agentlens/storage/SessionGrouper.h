#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "agentlens/proxy/RequestContext.h"

namespace agentlens {

using Json = nlohmann::json;

// Builds and queries agent session/source/task records from captured requests.
class SessionGrouper {
public:
    static SessionGrouper& instance();

    void ensureRequestContext(RequestContext& ctx);
    int regroup(const std::string& projectId = "");

    Json listSessions(const Json& filters) const;
    int countSessions(const Json& filters) const;
    Json getSession(const std::string& id) const;
    Json timeline(const std::string& id, int limit, int offset) const;
    Json aggregate() const;
    void closeSession(const std::string& id);

    Json listSources() const;
    Json listRules() const;
    std::string upsertRule(const Json& body);
    std::string updateRule(const std::string& id, const Json& body);
    bool deleteRule(const std::string& id);
};

} // namespace agentlens
