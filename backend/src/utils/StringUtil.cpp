#include "agentlens/utils/StringUtil.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <cstring>
#include <random>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace agentlens {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace((unsigned char)s[b])) ++b;
    while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::string toLower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return r;
}

std::string toUpper(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return (char)std::toupper(c); });
    return r;
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == delim) { out.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::string maskSecret(const std::string& secret) {
    if (secret.empty()) return "";
    if (secret.size() <= 8) return std::string(secret.size(), '*');
    return secret.substr(0, 4) + "****" + secret.substr(secret.size() - 4);
}

static std::string hexOf(const unsigned char* data, size_t len) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 0x0F]);
    }
    return out;
}

#ifdef _WIN32
std::string sha256Hex(const std::string& input) {
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    std::string out;
    if (!CryptAcquireContext(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return "";
    if (!CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        CryptReleaseContext(prov, 0);
        return "";
    }
    CryptHashData(hash, (const BYTE*)input.data(), (DWORD)input.size(), 0);
    BYTE buf[32];
    DWORD len = sizeof(buf);
    if (CryptGetHashParam(hash, HP_HASHVAL, buf, &len, 0)) out = hexOf(buf, len);
    CryptDestroyHash(hash);
    CryptReleaseContext(prov, 0);
    return out;
}

std::string randomHex(size_t bytes) {
    std::string buf(bytes, '\0');
    HCRYPTPROV prov = 0;
    if (CryptAcquireContext(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(prov, (DWORD)bytes, (BYTE*)&buf[0]);
        CryptReleaseContext(prov, 0);
        return hexOf((const unsigned char*)buf.data(), bytes);
    }
    std::random_device rd;
    for (size_t i = 0; i < bytes; ++i) buf[i] = (char)(rd() & 0xFF);
    return hexOf((const unsigned char*)buf.data(), bytes);
}
#else
// Portable fallback: FNV-based pseudo digest is NOT cryptographic. Only used on
// platforms without a platform crypto binding; documented in SECURITY.md.
#include <functional>
std::string sha256Hex(const std::string& input) {
    std::ostringstream oss;
    size_t h = std::hash<std::string>{}(input);
    oss << std::hex << h;
    return oss.str();
}
std::string randomHex(size_t bytes) {
    std::random_device rd;
    std::string buf(bytes, '\0');
    for (size_t i = 0; i < bytes; ++i) buf[i] = (char)(rd() & 0xFF);
    return hexOf((const unsigned char*)buf.data(), bytes);
}
#endif

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hexv = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int h = hexv(s[i + 1]), l = hexv(s[i + 2]);
            if (h >= 0 && l >= 0) {
                out.push_back((char)((h << 4) | l));
                i += 2;
                continue;
            }
        } else if (s[i] == '+') {
            out.push_back(' ');
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string urlEncode(const std::string& s) {
    static const char* digits = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(digits[c >> 4]);
            out.push_back(digits[c & 0xF]);
        }
    }
    return out;
}

std::string base64Encode(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    while (i + 2 < in.size()) {
        unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8) | (unsigned char)in[i + 2];
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back(tbl[v & 63]);
        i += 3;
    }
    if (i + 1 == in.size()) {
        unsigned v = ((unsigned char)in[i] << 16);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

std::string base64Decode(const std::string& in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string out;
    int buf = 0, bits = 0;
    for (char c : in) {
        if (c == '=') break;
        int v = val(c);
        if (v < 0) continue;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((char)((buf >> bits) & 0xFF));
        }
    }
    return out;
}

std::string safeFilename(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (std::isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') out.push_back(c);
        else out.push_back('_');
    }
    if (out.empty()) out = "file";
    if (out == "." || out == "..") out = "_";
    return out;
}

bool isProbablyJson(const std::string& s) {
    for (char c : s) {
        if (std::isspace((unsigned char)c)) continue;
        return c == '{' || c == '[' || c == '"' || c == '-' || (c >= '0' && c <= '9') ||
               c == 't' || c == 'f' || c == 'n';
    }
    return false;
}

std::string truncate(const std::string& s, size_t maxLen) {
    if (s.size() <= maxLen) return s;
    return s.substr(0, maxLen);
}

int64_t toInt64(const std::string& s, int64_t def) {
    if (s.empty()) return def;
    try {
        size_t idx = 0;
        long long v = std::stoll(s, &idx);
        if (idx == 0) return def;
        return (int64_t)v;
    } catch (...) {
        return def;
    }
}

} // namespace agentlens
