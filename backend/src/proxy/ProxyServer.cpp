#include "agentlens/proxy/ProxyServer.h"
#include "agentlens/proxy/ProxyEngine.h"
#include "agentlens/proxy/RequestContext.h"
#include "agentlens/api/ApiRouter.h"
#include "agentlens/api/ApiUtil.h"
#include "agentlens/security/Auth.h"
#include "agentlens/security/LocalKeyManager.h"
#include "agentlens/events/EventBus.h"
#include "agentlens/core/AppPaths.h"
#include "agentlens/core/ConfigManager.h"
#include "agentlens/storage/SessionGrouper.h"
#include "agentlens/core/Logger.h"
#include "agentlens/utils/StringUtil.h"

#include <sstream>
#include <fstream>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>

namespace agentlens {

ProxyServer& ProxyServer::instance() {
    static ProxyServer inst;
    return inst;
}

static std::vector<std::pair<std::string, std::string>>
toHeaderList(const httplib::Headers& headers) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& kv : headers) out.emplace_back(kv.first, kv.second);
    return out;
}

// Thread-safe chunk queue used to bridge the engine's push callbacks to
// httplib's pull-based content provider, enabling genuine real-time streaming.
namespace {
struct ChunkQueue {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<std::string> items;
    bool done = false;

    void push(const char* data, size_t len) {
        std::lock_guard<std::mutex> lk(mu);
        items.emplace_back(data, len);
        cv.notify_all();
    }
    void finish() {
        std::lock_guard<std::mutex> lk(mu);
        done = true;
        cv.notify_all();
    }
    // Waits until an item is available or the queue is finished.
    // Returns 1 = item, 0 = timeout, -1 = done & empty.
    int pop(std::string& out, int timeoutMs) {
        std::unique_lock<std::mutex> lk(mu);
        cv.wait_for(lk, std::chrono::milliseconds(timeoutMs),
                    [&] { return !items.empty() || done; });
        if (!items.empty()) {
            out = std::move(items.front());
            items.pop_front();
            return 1;
        }
        return done ? -1 : 0;
    }
};
} // namespace

bool ProxyServer::handleProxy(const httplib::Request& req, httplib::Response& res) {
    std::string presented = api::apiKeyFromRequest(req);
    std::string keyId, projectId, modelBinding, ruleBinding, err;
    if (!LocalKeyManager::instance().verify(presented, keyId, projectId, modelBinding, ruleBinding, err)) {
        api::jsonError(res, 401, err.empty() ? "Invalid local API key" : err, "authentication_error");
        return true;
    }

    auto ctx = RequestContext::create(req.method, req.path);
    ctx->headers = toHeaderList(req.headers);
    ctx->originalBody = req.body;
    ctx->currentBody = req.body;
    ctx->projectId = projectId;
    ctx->localKeyId = keyId;
    if (!modelBinding.empty()) ctx->model = modelBinding;
    ctx->agentSource = req.get_header_value("User-Agent");
    ctx->sessionId = req.get_header_value("X-Session-Id");
    ctx->taskId = req.get_header_value("X-Task-Id");
    std::string traceHdr = req.get_header_value("X-Trace-Id");
    if (!traceHdr.empty()) ctx->traceId = traceHdr;
    SessionGrouper::instance().ensureRequestContext(*ctx);

    Json body = api::bodyJson(req);
    bool streamClient = false;
    if (body.is_object() && body.value("stream", false)) streamClient = true;
    if (req.get_header_value("Accept").find("text/event-stream") != std::string::npos)
        streamClient = true;

    Logger::instance().info("proxy", req.method + " " + req.path + " key=" + keyId +
                            (streamClient ? " [stream]" : ""));

    if (!streamClient) {
        ProxyResult result;
        try {
            result = ProxyEngine::instance().process(ctx, false, nullptr);
        } catch (const std::exception& e) {
            Logger::instance().error("proxy", std::string("process threw: ") + e.what());
            api::jsonError(res, 500, std::string("internal error: ") + e.what(), "internal_error");
            return true;
        } catch (...) {
            Logger::instance().error("proxy", "process threw unknown exception");
            api::jsonError(res, 500, "internal error", "internal_error");
            return true;
        }
        res.status = result.statusCode;
        for (const auto& kv : result.headers) {
            std::string l = toLower(kv.first);
            if (l == "content-length" || l == "transfer-encoding" || l == "connection") continue;
            res.set_header(kv.first, kv.second);
        }
        if (!res.has_header("Content-Type")) res.set_header("Content-Type", "application/json");
        res.set_content(result.body, res.get_header_value("Content-Type"));
        return true;
    }

    // Streaming: run the engine on a worker thread, bridge chunks via a queue.
    auto queue = std::make_shared<ChunkQueue>();
    auto resultHolder = std::make_shared<ProxyResult>();
    auto engineDone = std::make_shared<std::atomic<bool>>(false);
    auto firstReady = std::make_shared<std::mutex>();
    auto firstCv = std::make_shared<std::condition_variable>();
    auto firstSignaled = std::make_shared<bool>(false);
    auto hadChunks = std::make_shared<std::atomic<bool>>(false);

    std::thread worker([=]() {
        ProxyResult result = ProxyEngine::instance().process(
            ctx, true,
            [queue, firstReady, firstCv, firstSignaled, hadChunks](const char* data, size_t len) {
                hadChunks->store(true);
                queue->push(data, len);
                {
                    std::lock_guard<std::mutex> lk(*firstReady);
                    if (!*firstSignaled) { *firstSignaled = true; firstCv->notify_all(); }
                }
            });
        *resultHolder = result;
        engineDone->store(true);
        queue->finish();
        {
            std::lock_guard<std::mutex> lk(*firstReady);
            if (!*firstSignaled) { *firstSignaled = true; firstCv->notify_all(); }
        }
    });

    // Wait for either the first chunk or engine completion to decide how to respond.
    {
        std::unique_lock<std::mutex> lk(*firstReady);
        firstCv->wait(lk, [&] { return *firstSignaled; });
    }

    bool streaming = hadChunks->load();
    if (!streaming && engineDone->load()) {
        // Engine produced a non-stream result (mock/error/block).
        worker.join();
        ProxyResult result = *resultHolder;
        res.status = result.statusCode;
        for (const auto& kv : result.headers) {
            std::string l = toLower(kv.first);
            if (l == "content-length" || l == "transfer-encoding" || l == "connection") continue;
            res.set_header(kv.first, kv.second);
        }
        if (!res.has_header("Content-Type")) res.set_header("Content-Type", "application/json");
        res.set_content(result.body, res.get_header_value("Content-Type"));
        return true;
    }

    // True streaming response.
    res.status = 200;
    for (const auto& kv : resultHolder->headers) {
        std::string l = toLower(kv.first);
        if (l == "content-length" || l == "transfer-encoding" || l == "connection" ||
            l == "content-type") continue;
        res.set_header(kv.first, kv.second);
    }
    res.set_header("Content-Type", "text/event-stream");
    res.set_header("Cache-Control", "no-cache");
    res.set_header("X-Accel-Buffering", "no");

    auto workerPtr = std::make_shared<std::thread>(std::move(worker));
    res.set_chunked_content_provider(
        "text/event-stream",
        [queue, workerPtr](size_t, httplib::DataSink& sink) -> bool {
            std::string chunk;
            int r = queue->pop(chunk, 30000);
            if (r == 1) {
                return sink.write(chunk.data(), chunk.size());
            }
            if (r == -1) {
                if (workerPtr->joinable()) workerPtr->join();
                // sink.done() writes the terminating chunk; returning false here
                // makes httplib treat the completed stream as Canceled and can
                // reset the connection before the client reads the terminator.
                sink.done();
                return true;
            }
            // timeout: keep alive with an SSE comment
            static const char kKeep[] = ": keepalive\n\n";
            return sink.write(kKeep, sizeof(kKeep) - 1);
        },
        [workerPtr](bool) {
            if (workerPtr->joinable()) workerPtr->join();
        });
    return true;
}

bool ProxyServer::start(const std::string& host, int port, std::string& err) {
    if (running_.load()) return true;
    host_ = host;
    configuredPort_ = port;
    fallbackActive_ = false;
    svr_ = std::make_unique<httplib::Server>();

    svr_->set_pre_routing_handler([this](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Access-Control-Allow-Origin", "*");
        res.set_header("Access-Control-Allow-Headers",
                       "Authorization, Content-Type, X-AgentLens-Token, X-Session-Id, X-Task-Id, "
                       "X-Trace-Id, x-api-key, x-goog-api-key");
        res.set_header("Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS");
        if (req.method == "OPTIONS") {
            res.status = 204;
            return httplib::Server::HandlerResponse::Handled;
        }

        if (startsWith(req.path, "/v1/") || startsWith(req.path, "/v1beta/")) {
            // Body is not yet read at pre-routing time; let the route handlers
            // below (registered for POST/GET) process the proxy request.
            return httplib::Server::HandlerResponse::Unhandled;
        }

        if (startsWith(req.path, "/api/v1/")) {
            if (req.path == "/api/v1/auth/bootstrap" || req.path == "/api/v1/health") {
                return httplib::Server::HandlerResponse::Unhandled;
            }
            Auth& auth = Auth::instance();
            if (auth.requireAuth()) {
                std::string tok = api::bearerToken(req);
                if (!auth.validate(tok)) {
                    api::jsonError(res, 401, "Management token required", "unauthorized");
                    return httplib::Server::HandlerResponse::Handled;
                }
            }
            return httplib::Server::HandlerResponse::Unhandled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    svr_->Get("/api/v1/health", [](const httplib::Request&, httplib::Response& res) {
        api::jsonOk(res, Json{{"status", "ok"}, {"version", "1.1.0"},
                              {"port", ProxyServer::instance().port()},
                              {"configuredPort", ProxyServer::instance().configuredPort()},
                              {"portFallback", ProxyServer::instance().fallbackActive()}});
    });

    svr_->Post("/api/v1/auth/bootstrap", [](const httplib::Request& req, httplib::Response& res) {
        std::string remote = req.remote_addr;
        if (remote != "127.0.0.1" && remote != "::1" && remote != "localhost") {
            api::jsonError(res, 403, "Bootstrap only allowed from loopback", "forbidden");
            return;
        }
        std::string bootstrap = Auth::instance().bootstrapToken();
        std::string session = Auth::instance().issueSession();
        api::jsonOk(res, Json{{"sessionToken", session}, {"bootstrapToken", bootstrap},
                              {"requireAuth", Auth::instance().requireAuth()}});
    });

    svr_->Post("/api/v1/auth/logout", [](const httplib::Request& req, httplib::Response& res) {
        Auth::instance().revoke(api::bearerToken(req));
        api::jsonOk(res, Json{{"ok", true}});
    });

    svr_->Get("/api/v1/events", [](const httplib::Request& req, httplib::Response& res) {
        Auth& auth = Auth::instance();
        if (auth.requireAuth()) {
            std::string tok = req.get_param_value("token");
            if (tok.empty()) tok = api::bearerToken(req);
            if (!auth.validate(tok)) {
                api::jsonError(res, 401, "Management token required", "unauthorized");
                return;
            }
        }
        auto subId = EventBus::instance().subscribe();
        // Start from the client's last seen event id (SSE reconnect) unless the
        // client explicitly asks to replay the ring buffer from the start.
        uint64_t startId = 0;
        std::string lastEventId = req.get_header_value("Last-Event-ID");
        if (lastEventId.empty()) lastEventId = req.get_param_value("lastId");
        if (!lastEventId.empty()) {
            try { startId = std::stoull(lastEventId); } catch (...) { startId = 0; }
        } else if (req.get_param_value("replay") != "1") {
            startId = EventBus::instance().latestId();
        }
        auto lastId = std::make_shared<uint64_t>(startId);
        res.set_header("Cache-Control", "no-cache");
        res.set_header("X-Accel-Buffering", "no");
        res.set_chunked_content_provider(
            "text/event-stream",
            [subId, lastId](size_t, httplib::DataSink& sink) -> bool {
                auto events = EventBus::instance().drain(subId, *lastId, 15000);
                std::string out;
                for (const auto& e : events) out += EventBus::toSse(e);
                if (out.empty()) out = ": keepalive\n\n";
                return sink.write(out.data(), out.size());
            },
            [subId](bool) { EventBus::instance().unsubscribe(subId); });
    });

    api::registerAllRoutes(*svr_);

    // --- Proxy surface routes (body available here) ---
    auto proxyHandler = [this](const httplib::Request& req, httplib::Response& res) {
        handleProxy(req, res);
    };
    svr_->Post(R"(/v1/.*)", proxyHandler);
    svr_->Get(R"(/v1/.*)", proxyHandler);
    svr_->Post(R"(/v1beta/.*)", proxyHandler);
    svr_->Get(R"(/v1beta/.*)", proxyHandler);
    svr_->Post(R"(/mcp.*)", proxyHandler);
    svr_->Get(R"(/mcp.*)", proxyHandler);

    std::string webDir = AppPaths::instance().webDir();
    if (!webDir.empty()) {
        svr_->set_mount_point("/", webDir);
        svr_->set_error_handler([](const httplib::Request& req, httplib::Response& res) {
            if (res.status == 404 && req.method == "GET" &&
                !startsWith(req.path, "/api/") && !startsWith(req.path, "/v1") &&
                !startsWith(req.path, "/mcp")) {
                std::string indexPath = AppPaths::instance().webDir() + "/index.html";
                std::ifstream f(indexPath, std::ios::binary);
                if (f) {
                    std::stringstream ss;
                    ss << f.rdbuf();
                    res.status = 200;
                    res.set_content(ss.str(), "text/html; charset=utf-8");
                }
            }
        });
    }

    bool bound = svr_->bind_to_port(host, port);
    if (!bound) {
        // Configured port is busy. Fall back to an OS-assigned free port so the
        // app still starts; the configured port is preserved in the config so the
        // next launch will try it again.
        Logger::instance().warn("server", "Port " + std::to_string(port) +
            " is in use; falling back to an available port for this session");
        int actual = svr_->bind_to_any_port(host);
        if (actual <= 0) {
            err = "Failed to bind " + host + ":" + std::to_string(port) +
                  " (port in use) and no fallback port was available";
            svr_.reset();
            return false;
        }
        port_ = actual;
        fallbackActive_ = true;
    } else {
        port_ = port;
    }

    running_.store(true);
    thread_ = std::thread([this]() {
        Logger::instance().info("server", "Listening on " + host_ + ":" + std::to_string(port_));
        svr_->listen_after_bind();
        running_.store(false);
    });
    return true;
}

void ProxyServer::stop() {
    if (!running_.load()) return;
    running_.store(false);
    if (svr_) svr_->stop();
    if (thread_.joinable()) thread_.join();
    svr_.reset();
    Logger::instance().info("server", "Server stopped");
}

} // namespace agentlens
