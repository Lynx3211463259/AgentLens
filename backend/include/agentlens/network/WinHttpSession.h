#pragma once
#include <string>

namespace agentlens {

struct ParsedUrl {
    bool valid = false;
    bool https = false;
    std::string host;
    int port = 0;
    std::string path;    // includes leading '/'
    std::string query;
};

ParsedUrl parseUrl(const std::string& url);

} // namespace agentlens
