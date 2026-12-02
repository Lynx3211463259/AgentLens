#pragma once
#include <string>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

// Export captured requests/responses as HAR 1.2 or JSONL. Masking is applied
// at the export boundary; stored data is never modified.
class Exporter {
public:
    static Exporter& instance();

    // Resolve filters to request IDs. Supports limit/offset, projectId, model,
    // state, from/to and requestIds.
    Json resolveRequests(const Json& filters);

    // Serialize a set of requests. opts: format, masking, includeResponse.
    std::string serialize(const Json& requestIds, const Json& opts);

    static std::string contentType(const std::string& format);
    static std::string fileExtension(const std::string& format);

private:
    Exporter() = default;
};

} // namespace agentlens
