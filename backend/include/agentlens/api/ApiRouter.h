#pragma once
#include "httplib.h"

namespace agentlens {

// Registers management API routes (/api/v1/...) on the server. Each domain has
// its own translation unit; this aggregates them.
namespace api {

void registerProjectRoutes(httplib::Server& svr);
void registerProviderRoutes(httplib::Server& svr);
void registerRequestRoutes(httplib::Server& svr);
void registerToolRoutes(httplib::Server& svr);
void registerDiffRoutes(httplib::Server& svr);
void registerSearchRoutes(httplib::Server& svr);
void registerExportRoutes(httplib::Server& svr);
void registerAuditRoutes(httplib::Server& svr);
void registerBudgetRoutes(httplib::Server& svr);
void registerHealthRoutes(httplib::Server& svr);
void registerOtelRoutes(httplib::Server& svr);
void registerMaskingRoutes(httplib::Server& svr);
void registerSessionRoutes(httplib::Server& svr);
void registerScheduleRoutes(httplib::Server& svr);
void registerTraceRoutes(httplib::Server& svr);
void registerAnalyticsRoutes(httplib::Server& svr);
void registerMockRoutes(httplib::Server& svr);
void registerReplayRoutes(httplib::Server& svr);
void registerLabRoutes(httplib::Server& svr);
void registerStorageRoutes(httplib::Server& svr);
void registerSettingsRoutes(httplib::Server& svr);
void registerNotificationRoutes(httplib::Server& svr);
void registerRuleRoutes(httplib::Server& svr);
void registerTemplateRoutes(httplib::Server& svr);

// Registers all of the above.
void registerAllRoutes(httplib::Server& svr);

} // namespace api
} // namespace agentlens
