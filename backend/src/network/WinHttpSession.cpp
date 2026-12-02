#include "agentlens/network/WinHttpSession.h"
#include "agentlens/utils/StringUtil.h"

#include <cstdlib>

namespace agentlens {

ParsedUrl parseUrl(const std::string& url) {
    ParsedUrl out;
    std::string u = url;
    if (startsWith(toLower(u), "https://")) {
        out.https = true;
        u = u.substr(8);
    } else if (startsWith(toLower(u), "http://")) {
        out.https = false;
        u = u.substr(7);
    } else {
        // assume https
        out.https = true;
    }
    size_t slash = u.find('/');
    std::string hostPort = (slash == std::string::npos) ? u : u.substr(0, slash);
    std::string rest = (slash == std::string::npos) ? "/" : u.substr(slash);

    size_t colon = hostPort.find(':');
    if (colon != std::string::npos) {
        out.host = hostPort.substr(0, colon);
        out.port = (int)toInt64(hostPort.substr(colon + 1), 0);
    } else {
        out.host = hostPort;
        out.port = out.https ? 443 : 80;
    }
    if (out.port <= 0) out.port = out.https ? 443 : 80;

    size_t q = rest.find('?');
    if (q != std::string::npos) {
        out.path = rest.substr(0, q);
        out.query = rest.substr(q + 1);
    } else {
        out.path = rest;
    }
    if (out.path.empty()) out.path = "/";
    out.valid = !out.host.empty();
    return out;
}

} // namespace agentlens
