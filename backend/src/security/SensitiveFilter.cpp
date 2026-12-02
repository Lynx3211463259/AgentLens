#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/StringUtil.h"

#include <algorithm>
#include <mutex>
#include <cctype>
#include <regex>
#include <set>

namespace agentlens {

namespace {

struct MaskRule {
    std::string kind;
    std::string pattern;
    std::string replacement;
    std::string scope;
};

std::vector<MaskRule> loadRules(const std::string& scope) {
    std::vector<MaskRule> out;
    if (!ConfigManager::instance().getBool("masking.enabled", true)) return out;
    if (!scope.empty() && !ConfigManager::instance().getBool("masking." + scope, true)) return out;
    if (!DatabaseManager::instance().isOpen()) return out;
    auto rows = DatabaseManager::instance().query(
        "SELECT kind,pattern,replacement,scope FROM masking_rules WHERE enabled=1 ORDER BY priority ASC, created_at ASC");
    for (const auto& row : rows) {
        std::string scopes = row.value("scope", "display,log,export");
        if (!scope.empty() && scopes.find(scope) == std::string::npos) continue;
        out.push_back({row.value("kind", "key"), row.value("pattern", ""),
                       row.value("replacement", "****"), scopes});
    }
    return out;
}

bool matchesKey(const std::string& key, const std::string& pattern) {
    if (pattern.empty()) return false;
    std::string k = toLower(key);
    std::string p = toLower(pattern);
    if (p.front() == '*' && p.back() == '*') return k.find(p.substr(1, p.size() - 2)) != std::string::npos;
    if (p.back() == '*') return k.rfind(p.substr(0, p.size() - 1), 0) == 0;
    if (p.front() == '*') {
        std::string suffix = p.substr(1);
        return k.size() >= suffix.size() && k.compare(k.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
    return k == p;
}

Json applyRulesToJson(const Json& in, const std::vector<MaskRule>& rules,
                      const std::string& scope, int depth) {
    if (depth > 64) return "<max-depth>";
    if (in.is_object()) {
        Json out = Json::object();
        for (auto it = in.begin(); it != in.end(); ++it) {
            bool replaced = false;
            for (const auto& rule : rules) {
                if (rule.kind != "key" || !matchesKey(it.key(), rule.pattern)) continue;
                if (rule.scope.find(scope) == std::string::npos) continue;
                if (it.value().is_string()) out[it.key()] = rule.replacement;
                else out[it.key()] = Json(rule.replacement);
                replaced = true;
                break;
            }
            if (!replaced) out[it.key()] = applyRulesToJson(it.value(), rules, scope, depth + 1);
        }
        return out;
    }
    if (in.is_array()) {
        Json out = Json::array();
        for (const auto& v : in) out.push_back(applyRulesToJson(v, rules, scope, depth + 1));
        return out;
    }
    if (in.is_string()) {
        std::string s = in.get<std::string>();
        for (const auto& rule : rules) {
            if (rule.scope.find(scope) == std::string::npos) continue;
            if (rule.kind == "regex") {
                try {
                    std::regex re(rule.pattern);
                    s = std::regex_replace(s, re, rule.replacement);
                } catch (...) { /* invalid rules are ignored */ }
            } else if (rule.kind == "value") {
                if (s == rule.pattern) s = rule.replacement;
            }
        }
        return s;
    }
    return in;
}

} // namespace

SensitiveFilter::SensitiveFilter() {
    sensitiveKeys_ = {
        "authorization", "x-api-key", "api-key", "apikey", "api_key",
        "x-goog-api-key", "anthropic-api-key", "proxy-authorization",
        "cookie", "set-cookie", "secret", "token", "password",
        "access_token", "refresh_token", "client_secret",
        "openai-api-key", "azure-api-key", "x-api-token"
    };
}

SensitiveFilter& SensitiveFilter::instance() {
    static SensitiveFilter inst;
    return inst;
}

void SensitiveFilter::addSensitiveKey(const std::string& key) {
    std::lock_guard<std::mutex> lk(mu_);
    sensitiveKeys_.push_back(toLower(key));
}

bool SensitiveFilter::isSensitiveKey(const std::string& key) const {
    std::lock_guard<std::mutex> lk(mu_);
    std::string k = toLower(key);
    for (const auto& s : sensitiveKeys_) {
        if (k == s || k.find(s) != std::string::npos) return true;
    }
    return false;
}

std::string SensitiveFilter::maskHeaderValue(const std::string& headerName,
                                             const std::string& value) const {
    if (isSensitiveKey(headerName)) {
        // Preserve scheme prefix (Bearer, Basic) if present
        auto sp = value.find(' ');
        if (sp != std::string::npos && sp < 12) {
            return value.substr(0, sp + 1) + maskSecret(value.substr(sp + 1));
        }
        return maskSecret(value);
    }
    return value;
}

static Json maskJsonRec(const Json& in, const SensitiveFilter& f, bool maskMedia, int depth) {
    if (depth > 64) return "<max-depth>";
    if (in.is_object()) {
        Json out = Json::object();
        for (auto it = in.begin(); it != in.end(); ++it) {
            if (f.isSensitiveKey(it.key()) && it.value().is_string()) {
                out[it.key()] = maskSecret(it.value().get<std::string>());
            } else {
                out[it.key()] = maskJsonRec(it.value(), f, maskMedia, depth + 1);
            }
        }
        return out;
    }
    if (in.is_array()) {
        Json out = Json::array();
        for (const auto& v : in) out.push_back(maskJsonRec(v, f, maskMedia, depth + 1));
        return out;
    }
    if (maskMedia && in.is_string()) {
        const std::string& s = in.get_ref<const std::string&>();
        if (s.size() > 2048 && (s.rfind("data:", 0) == 0)) {
            return "<data-uri " + std::to_string(s.size()) + " bytes>";
        }
        if (s.size() > 8192 && s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=\n\r") == std::string::npos) {
            return "<base64 " + std::to_string(s.size()) + " bytes>";
        }
    }
    return in;
}

Json SensitiveFilter::maskJson(const Json& in, bool maskMedia) const {
    return maskJsonRec(in, *this, maskMedia, 0);
}

Json SensitiveFilter::applyRules(const Json& in, const std::string& scope) const {
    return applyRulesToJson(in, loadRules(scope), scope, 0);
}

std::string SensitiveFilter::applyRulesToText(const std::string& text,
                                              const std::string& scope) const {
    std::string out = text;
    for (const auto& rule : loadRules(scope)) {
        if (rule.scope.find(scope) == std::string::npos) continue;
        if (rule.kind == "regex") {
            try {
                std::regex re(rule.pattern);
                out = std::regex_replace(out, re, rule.replacement);
            } catch (...) { /* invalid rules are ignored */ }
        } else if (rule.kind == "value" && out == rule.pattern) {
            out = rule.replacement;
        }
    }
    return out;
}

std::string SensitiveFilter::maskText(const std::string& text) const {
    std::string out = text;
    // Mask common header patterns:  Authorization: Bearer xxx
    static const char* patterns[] = {
        "Authorization: Bearer ", "authorization: bearer ",
        "Authorization: ", "x-api-key: ", "X-Api-Key: ", "api-key: ", "api_key=", "token="
    };
    for (const char* p : patterns) {
        size_t pos = 0;
        std::string ps(p);
        while ((pos = out.find(ps, pos)) != std::string::npos) {
            size_t start = pos + ps.size();
            size_t end = out.find_first_of("\r\n\"', ", start);
            if (end == std::string::npos) end = out.size();
            if (end > start + 4) {
                std::string val = out.substr(start, end - start);
                out.replace(start, end - start, maskSecret(val));
            }
            pos = start + 4;
        }
    }
    // Mask OpenAI style keys anywhere
    size_t pos = 0;
    while ((pos = out.find("sk-", pos)) != std::string::npos) {
        size_t end = pos + 3;
        while (end < out.size() && (std::isalnum((unsigned char)out[end]) || out[end] == '-' || out[end] == '_')) ++end;
        if (end - pos > 12) {
            out.replace(pos, end - pos, out.substr(pos, 3) + "****");
            pos += 7;
        } else {
            pos += 3;
        }
    }
    return out;
}

} // namespace agentlens
