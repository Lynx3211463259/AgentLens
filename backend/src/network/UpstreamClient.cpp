#include "agentlens/network/UpstreamClient.h"
#include "agentlens/network/WinHttpSession.h"
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/core/Logger.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#endif

#include <algorithm>
#include <thread>
#include <chrono>

namespace agentlens {

#ifdef _WIN32

namespace {

std::wstring toWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

struct WinHttpHandles {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    ~WinHttpHandles() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
};

// Perform common setup; returns false and fills error on failure.
bool setupRequest(WinHttpHandles& h, const UpstreamRequest& req, const ParsedUrl& url,
                  std::string& err) {
    h.session = WinHttpOpen(L"AgentLens/1.0",
                            req.proxyUrl.empty() ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                                 : WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                            req.proxyUrl.empty() ? WINHTTP_NO_PROXY_NAME : toWide(req.proxyUrl).c_str(),
                            WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h.session) { err = "WinHttpOpen failed"; return false; }

    int connectTimeout = req.connectTimeoutMs > 0 ? req.connectTimeoutMs : 15000;
    WinHttpSetTimeouts(h.session, connectTimeout, connectTimeout, req.timeoutMs, req.timeoutMs);

    h.connect = WinHttpConnect(h.session, toWide(url.host).c_str(), (INTERNET_PORT)url.port, 0);
    if (!h.connect) { err = "WinHttpConnect failed: " + url.host; return false; }

    std::wstring verb = toWide(req.method);
    std::wstring path = toWide(url.path + (url.query.empty() ? "" : "?" + url.query));
    DWORD flags = url.https ? WINHTTP_FLAG_SECURE : 0;
    h.request = WinHttpOpenRequest(h.connect, verb.c_str(), path.c_str(), nullptr,
                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!h.request) { err = "WinHttpOpenRequest failed"; return false; }

    // TLS: by default verify certificates. Allow insecure only if explicitly asked.
    if (!req.tlsVerify) {
        DWORD secFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                         SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(h.request, WINHTTP_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));
    }

    std::wstring headerBlock;
    for (const auto& kv : req.headers) {
        std::string name = kv.first;
        std::string lower = toLower(name);
        if (lower == "content-length" || lower == "host" || lower == "connection") continue;
        headerBlock += toWide(name + ": " + kv.second) + L"\r\n";
    }
    if (!headerBlock.empty()) {
        WinHttpAddRequestHeaders(h.request, headerBlock.c_str(), (DWORD)-1,
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> readHeaders(HINTERNET request) {
    std::vector<std::pair<std::string, std::string>> out;
    DWORD size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                        WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return out;
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                             WINHTTP_HEADER_NAME_BY_INDEX, &buf[0], &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        return out;
    }
    std::string raw = toUtf8(buf);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t eol = raw.find("\r\n", pos);
        if (eol == std::string::npos) break;
        std::string line = raw.substr(pos, eol - pos);
        pos = eol + 2;
        if (line.empty()) break;
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string name = trim(line.substr(0, colon));
            std::string val = trim(line.substr(colon + 1));
            out.emplace_back(name, val);
        }
    }
    return out;
}

std::string headerValue(const std::vector<std::pair<std::string, std::string>>& headers,
                        const std::string& name) {
    for (const auto& kv : headers) {
        if (toLower(kv.first) == toLower(name)) return kv.second;
    }
    return "";
}

} // namespace

UpstreamClient& UpstreamClient::instance() {
    static UpstreamClient inst;
    return inst;
}

UpstreamResponse UpstreamClient::send(const UpstreamRequest& req, std::atomic<bool>* cancel) {
    UpstreamResponse resp;
    ParsedUrl url = parseUrl(req.url);
    if (!url.valid) { resp.error = "invalid url"; return resp; }
    int64_t start = nowMillis();

    WinHttpHandles h;
    std::string err;
    if (!setupRequest(h, req, url, err)) { resp.error = err; return resp; }

    BOOL ok = WinHttpSendRequest(h.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 req.body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)req.body.data(),
                                 (DWORD)req.body.size(), (DWORD)req.body.size(), 0);
    if (!ok) { resp.error = "send failed: " + std::to_string(GetLastError()); return resp; }
    if (!WinHttpReceiveResponse(h.request, nullptr)) {
        resp.error = "receive failed: " + std::to_string(GetLastError());
        return resp;
    }
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(h.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    resp.statusCode = (int)status;
    resp.headers = readHeaders(h.request);
    resp.contentType = headerValue(resp.headers, "Content-Type");

    bool first = true;
    while (true) {
        if (cancel && cancel->load()) { resp.aborted = true; resp.error = "aborted"; break; }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.request, &avail)) {
            if (first) resp.error = "query data failed: " + std::to_string(GetLastError());
            break;
        }
        if (avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(h.request, &chunk[0], avail, &read)) break;
        if (read == 0) break;
        if (first) { resp.ttftMs = nowMillis() - start; first = false; }
        resp.body.append(chunk.data(), read);
    }
    resp.totalMs = nowMillis() - start;
    return resp;
}

UpstreamResponse UpstreamClient::sendStream(
    const UpstreamRequest& req,
    std::function<void(int, const std::vector<std::pair<std::string, std::string>>&)> onHeaders,
    ChunkCallback onChunk,
    std::atomic<bool>* cancel) {
    UpstreamResponse resp;
    resp.isStream = true;
    ParsedUrl url = parseUrl(req.url);
    if (!url.valid) { resp.error = "invalid url"; return resp; }
    int64_t start = nowMillis();

    WinHttpHandles h;
    std::string err;
    if (!setupRequest(h, req, url, err)) { resp.error = err; return resp; }

    BOOL ok = WinHttpSendRequest(h.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 req.body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)req.body.data(),
                                 (DWORD)req.body.size(), (DWORD)req.body.size(), 0);
    if (!ok) { resp.error = "send failed: " + std::to_string(GetLastError()); return resp; }
    if (!WinHttpReceiveResponse(h.request, nullptr)) {
        resp.error = "receive failed: " + std::to_string(GetLastError());
        return resp;
    }
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(h.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    resp.statusCode = (int)status;
    resp.headers = readHeaders(h.request);
    resp.contentType = headerValue(resp.headers, "Content-Type");
    if (onHeaders) onHeaders(resp.statusCode, resp.headers);

    bool first = true;
    bool stop = false;
    while (!stop) {
        if (cancel && cancel->load()) { resp.aborted = true; resp.error = "aborted"; break; }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.request, &avail)) {
            if (first) resp.error = "query data failed: " + std::to_string(GetLastError());
            break;
        }
        if (avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(h.request, &chunk[0], avail, &read)) break;
        if (read == 0) break;
        if (first) { resp.ttftMs = nowMillis() - start; first = false; }
        resp.chunkCount++;
        if (onChunk) {
            if (!onChunk(chunk.data(), read)) stop = true;
        }
    }
    resp.totalMs = nowMillis() - start;
    return resp;
}

bool UpstreamClient::isRetryableStatus(int status) {
    return status == 0 || status == 408 || status == 409 || status == 425 ||
           status == 429 || status >= 500;
}

bool UpstreamClient::testConnection(const std::string& baseUrl, const std::string& apiKey,
                                    const std::string& protocol, int timeoutMs,
                                    std::string& outMessage, int& outStatus) {
    UpstreamRequest req;
    req.method = "GET";
    req.timeoutMs = timeoutMs > 0 ? timeoutMs : 10000;
    req.connectTimeoutMs = 8000;
    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    std::string url = base + "/models";
    req.url = url;
    if (!apiKey.empty()) {
        if (protocol == "anthropic") {
            req.headers.push_back({"x-api-key", apiKey});
            req.headers.push_back({"anthropic-version", "2023-06-01"});
        } else if (protocol == "gemini") {
            req.headers.push_back({"x-goog-api-key", apiKey});
        } else {
            req.headers.push_back({"Authorization", "Bearer " + apiKey});
        }
    }
    req.headers.push_back({"Accept", "application/json"});
    UpstreamResponse r = send(req);
    outStatus = r.statusCode;
    if (!r.error.empty()) { outMessage = r.error; return false; }
    if (r.statusCode >= 200 && r.statusCode < 300) {
        outMessage = "Connection OK (HTTP " + std::to_string(r.statusCode) + ")";
        return true;
    }
    // 404 on /models is common but means reachable
    if (r.statusCode == 404) {
        outMessage = "Reachable (HTTP 404 on /models, endpoint may not support listing)";
        return true;
    }
    outMessage = "HTTP " + std::to_string(r.statusCode) + ": " + truncate(r.body, 300);
    return false;
}

#else
// Non-Windows stub using the same interface; documented as unsupported build.
UpstreamClient& UpstreamClient::instance() { static UpstreamClient i; return i; }
UpstreamResponse UpstreamClient::send(const UpstreamRequest&, std::atomic<bool>*) {
    UpstreamResponse r; r.error = "Upstream client not implemented on this platform"; return r;
}
UpstreamResponse UpstreamClient::sendStream(const UpstreamRequest&,
    std::function<void(int, const std::vector<std::pair<std::string, std::string>>&)>,
    ChunkCallback, std::atomic<bool>*) {
    UpstreamResponse r; r.error = "Upstream client not implemented on this platform"; return r;
}
bool UpstreamClient::isRetryableStatus(int status) { return status == 0 || status >= 500; }
bool UpstreamClient::testConnection(const std::string&, const std::string&, const std::string&,
                                    int, std::string& m, int& s) {
    m = "unsupported platform"; s = 0; return false;
}
#endif

} // namespace agentlens
