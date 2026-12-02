#include "agentlens/security/Auth.h"
#include "agentlens/utils/StringUtil.h"

#include <set>

namespace agentlens {

Auth& Auth::instance() {
    static Auth inst;
    return inst;
}

void Auth::initialize(bool requireAuth) {
    std::lock_guard<std::mutex> lk(mu_);
    requireAuth_ = requireAuth;
    bootstrap_ = randomHex(24);
    sessions_.clear();
}

bool Auth::requireAuth() const {
    std::lock_guard<std::mutex> lk(mu_);
    return requireAuth_;
}

std::string Auth::bootstrapToken() const {
    std::lock_guard<std::mutex> lk(mu_);
    return bootstrap_;
}

std::string Auth::issueSession() {
    std::lock_guard<std::mutex> lk(mu_);
    std::string tok = randomHex(24);
    sessions_.insert(tok);
    return tok;
}

bool Auth::validate(const std::string& token) const {
    std::lock_guard<std::mutex> lk(mu_);
    if (!requireAuth_) return true;
    if (token == bootstrap_) return true;
    return sessions_.count(token) > 0;
}

void Auth::revoke(const std::string& token) {
    std::lock_guard<std::mutex> lk(mu_);
    sessions_.erase(token);
}

} // namespace agentlens
