#pragma once
#include <cstdint>
#include <string>

namespace agentlens {

int64_t nowMillis();
int64_t nowMicros();
std::string iso8601(int64_t ms);
std::string iso8601Now();
std::string formatDuration(int64_t ms);
int64_t parseIso8601(const std::string& s);
std::string dateOnly(int64_t ms);
std::string startOfDayIso(int64_t ms);

} // namespace agentlens
