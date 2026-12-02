#pragma once
#include <string>

namespace agentlens {
std::string generateUuid();
std::string generateRequestId();
std::string generateTraceId();
std::string generateSpanId();
std::string generateId(const std::string& prefix);
} // namespace agentlens
