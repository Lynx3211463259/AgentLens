#include "agentlens/api/ApiRouter.h"

namespace agentlens {
namespace api {

void registerAllRoutes(httplib::Server& svr) {
    registerProjectRoutes(svr);
    registerProviderRoutes(svr);
    registerToolRoutes(svr);
    registerDiffRoutes(svr);
    registerSearchRoutes(svr);
    registerExportRoutes(svr);
    registerAuditRoutes(svr);
    registerBudgetRoutes(svr);
    registerHealthRoutes(svr);
    registerOtelRoutes(svr);
    registerMaskingRoutes(svr);
    registerSessionRoutes(svr);
    registerScheduleRoutes(svr);
    registerRequestRoutes(svr);
    registerTraceRoutes(svr);
    registerAnalyticsRoutes(svr);
    registerMockRoutes(svr);
    registerReplayRoutes(svr);
    registerLabRoutes(svr);
    registerStorageRoutes(svr);
    registerSettingsRoutes(svr);
    registerNotificationRoutes(svr);
    registerRuleRoutes(svr);
    registerTemplateRoutes(svr);
}

} // namespace api
} // namespace agentlens
