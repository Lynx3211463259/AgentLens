cmake_minimum_required(VERSION 3.16)
project(AgentLens VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# All compiled executables and staged web assets go to <root>/release.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/release)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ---------------------------------------------------------------------------
# Third party (header-only + sqlite amalgamation)
# ---------------------------------------------------------------------------
set(TP ${CMAKE_SOURCE_DIR}/third_party)

add_library(sqlite3 STATIC ${TP}/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${TP})
target_compile_definitions(sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_ENABLE_JSON1=1
    SQLITE_ENABLE_FTS5=1
    SQLITE_DQS=0)
if(WIN32)
  target_compile_definitions(sqlite3 PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_library(agentlens_core STATIC
    backend/src/core/Application.cpp
    backend/src/core/ConfigManager.cpp
    backend/src/core/Logger.cpp
    backend/src/core/AppPaths.cpp
    backend/src/core/Scheduler.cpp
    backend/src/utils/StringUtil.cpp
    backend/src/utils/TimeUtil.cpp
    backend/src/utils/Uuid.cpp
    backend/src/utils/JsonUtil.cpp
    backend/src/utils/TextDiff.cpp
    backend/src/security/SecretManager.cpp
    backend/src/security/SensitiveFilter.cpp
    backend/src/security/Auth.cpp
    backend/src/security/LocalKeyManager.cpp
    backend/src/storage/DatabaseManager.cpp
    backend/src/storage/Migrations.cpp
    backend/src/storage/RequestStore.cpp
    backend/src/storage/SessionGrouper.cpp
    backend/src/events/EventBus.cpp
    backend/src/events/NotificationManager.cpp
    backend/src/audit/AuditWriter.cpp
    backend/src/network/UpstreamClient.cpp
    backend/src/network/WinHttpSession.cpp
    backend/src/parser/RequestParser.cpp
    backend/src/parser/ResponseParser.cpp
    backend/src/parser/SseParser.cpp
    backend/src/provider/ProviderManager.cpp
    backend/src/provider/HealthMonitor.cpp
    backend/src/provider/OpenAIAdapter.cpp
    backend/src/provider/ProtocolTransform.cpp
    backend/src/proxy/ProxyServer.cpp
    backend/src/proxy/ProxyEngine.cpp
    backend/src/proxy/RequestContext.cpp
    backend/src/interceptor/InterceptionQueue.cpp
    backend/src/rules/RuleEngine.cpp
    backend/src/tracing/TraceManager.cpp
    backend/src/tracing/OtlpExporter.cpp
    backend/src/analytics/TokenAnalyzer.cpp
    backend/src/analytics/CostAnalyzer.cpp
    backend/src/analytics/BudgetEvaluator.cpp
    backend/src/analytics/ContextCompactor.cpp
    backend/src/mock/MockManager.cpp
    backend/src/replay/ReplayManager.cpp
    backend/src/testing/ScenarioRunner.cpp
    backend/src/testing/StressTester.cpp
    backend/src/testing/ScheduleRunner.cpp
    backend/src/api/ApiProject.cpp
    backend/src/api/ApiRouter.cpp
    backend/src/api/ApiProvider.cpp
    backend/src/api/ApiRequest.cpp
    backend/src/api/ApiTools.cpp
    backend/src/api/ApiDiff.cpp
    backend/src/api/ApiSearch.cpp
    backend/src/export/Exporter.cpp
    backend/src/api/ApiExport.cpp
    backend/src/api/ApiAudit.cpp
    backend/src/api/ApiBudget.cpp
    backend/src/api/ApiHealth.cpp
    backend/src/api/ApiOtel.cpp
    backend/src/api/ApiMasking.cpp
    backend/src/api/ApiSessions.cpp
    backend/src/api/ApiSchedules.cpp
    backend/src/api/ApiTrace.cpp
    backend/src/api/ApiAnalytics.cpp
    backend/src/api/ApiMock.cpp
    backend/src/api/ApiReplay.cpp
    backend/src/api/ApiLab.cpp
    backend/src/api/ApiStorage.cpp
    backend/src/api/ApiSettings.cpp
    backend/src/api/ApiNotifications.cpp
    backend/src/api/ApiRules.cpp
    backend/src/api/ApiTemplates.cpp
)

target_include_directories(agentlens_core PUBLIC
    ${CMAKE_SOURCE_DIR}/backend/include
    ${TP}
    ${TP}/nlohmann)

target_link_libraries(agentlens_core PUBLIC sqlite3)
if(WIN32)
  target_link_libraries(agentlens_core PUBLIC ws2_32 crypt32 winhttp iphlpapi shell32)
  target_compile_definitions(agentlens_core PUBLIC
      WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# ---------------------------------------------------------------------------
# Application executable
# ---------------------------------------------------------------------------
add_executable(agentlens backend/src/main/main.cpp)
target_link_libraries(agentlens PRIVATE agentlens_core)
target_compile_definitions(agentlens PRIVATE AGENTLENS_VERSION="${PROJECT_VERSION}")

if(WIN32)
  # Windows application icon + version resource (IDI_ICON1 must be the first
  # icon resource so Explorer uses it as the executable icon).
  enable_language(RC)
  target_sources(agentlens PRIVATE backend/src/main/agentlens.rc)
  set_target_properties(agentlens PROPERTIES
      RC_INCLUDE_DIR "${CMAKE_SOURCE_DIR}")
endif()

if(WIN32 AND (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"))
  target_link_options(agentlens PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(agentlens PRIVATE -static)
endif()

# Copy frontend dist next to the executable at build time if present
add_custom_command(TARGET agentlens POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:agentlens>/web
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            ${CMAKE_SOURCE_DIR}/frontend/dist
            $<TARGET_FILE_DIR:agentlens>/web
    COMMENT "Copying frontend dist to release/web")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
option(AGENTLENS_BUILD_TESTS "Build unit tests" OFF)
if(AGENTLENS_BUILD_TESTS)
  enable_testing()
  add_executable(agentlens_tests
      tests/unit/test_main.cpp
      tests/unit/test_json.cpp
      tests/unit/test_parser.cpp
      tests/unit/test_rules.cpp
      tests/unit/test_analytics.cpp
      tests/unit/test_mock.cpp
      tests/unit/test_database.cpp
      tests/unit/test_secret.cpp
      tests/unit/test_state_machine.cpp
      tests/unit/test_migrations.cpp
      tests/unit/test_eventbus.cpp
      tests/unit/test_notification_audit.cpp
      tests/unit/test_config.cpp
      tests/unit/test_diff.cpp
      tests/unit/test_export.cpp
    tests/unit/test_budget.cpp
    tests/unit/test_health.cpp
    tests/unit/test_schedule.cpp
    tests/unit/test_otlp.cpp
    tests/unit/test_masking.cpp
    tests/unit/test_sessions.cpp
    tests/unit/test_mcp.cpp
    tests/unit/test_compression.cpp
  )
  target_include_directories(agentlens_tests PRIVATE ${TP}/catch2 ${TP})
  target_link_libraries(agentlens_tests PRIVATE agentlens_core)
  if(WIN32 AND (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"))
    target_link_options(agentlens_tests PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_test(NAME unit_tests COMMAND agentlens_tests)

  add_executable(agentlens_integration_tests
      tests/integration/test_integration.cpp)
  target_include_directories(agentlens_integration_tests PRIVATE ${TP}/catch2 ${TP})
  target_link_libraries(agentlens_integration_tests PRIVATE agentlens_core)
  if(WIN32 AND (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"))
    target_link_options(agentlens_integration_tests PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_test(NAME integration_tests COMMAND agentlens_integration_tests)
endif()
