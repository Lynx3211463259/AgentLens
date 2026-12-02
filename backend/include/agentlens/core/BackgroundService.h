#pragma once
#include <string>

namespace agentlens {

// A long-lived background component with a clear lifecycle. Implementations own
// their own thread(s) and must stop cleanly and promptly in stop(). The
// Scheduler calls start() once at app init and stop() before the database is
// closed at shutdown. No detached threads are allowed — each service must join
// its worker(s) in stop().
class BackgroundService {
public:
    virtual ~BackgroundService() = default;
    virtual std::string name() const = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
};

} // namespace agentlens
