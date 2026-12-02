#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace agentlens {

std::string trim(const std::string& s);
std::string toLower(const std::string& s);
std::string toUpper(const std::string& s);
bool startsWith(const std::string& s, const std::string& p);
bool endsWith(const std::string& s, const std::string& p);
bool contains(const std::string& s, const std::string& p);
std::vector<std::string> split(const std::string& s, char delim);
std::string join(const std::vector<std::string>& v, const std::string& sep);
std::string replaceAll(std::string s, const std::string& from, const std::string& to);
std::string maskSecret(const std::string& secret);
std::string sha256Hex(const std::string& input);
std::string randomHex(size_t bytes);
std::string urlDecode(const std::string& s);
std::string urlEncode(const std::string& s);
std::string base64Encode(const std::string& in);
std::string base64Decode(const std::string& in);
std::string safeFilename(const std::string& name);
bool isProbablyJson(const std::string& s);
std::string truncate(const std::string& s, size_t maxLen);
int64_t toInt64(const std::string& s, int64_t def = 0);

} // namespace agentlens
