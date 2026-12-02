#include <catch.hpp>
#include "agentlens/core/ConfigManager.h"
#include "agentlens/security/SensitiveFilter.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/storage/Migrations.h"
#include "agentlens/utils/TimeUtil.h"
#include "agentlens/utils/Uuid.h"

#include <filesystem>

using namespace agentlens;
namespace fs = std::filesystem;

TEST_CASE("Configurable masking rules are forward-only and scoped", "[masking]") {
    std::string path = (fs::temp_directory_path() / ("al_mask_" + generateId("db") + ".db")).string();
    REQUIRE(DatabaseManager::instance().open(path, 4));
    std::string err;
    REQUIRE(Migrations::run(err));

    std::string now = iso8601Now();
    DatabaseManager::instance().execute(
        "INSERT INTO masking_rules (id,kind,pattern,replacement,enabled,scope,priority,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        {generateId("mask"), "key", "*token*", "<redacted>", 1, "display,export", 10, now, now});
    DatabaseManager::instance().execute(
        "INSERT INTO masking_rules (id,kind,pattern,replacement,enabled,scope,priority,created_at,updated_at) "
        "VALUES (?,?,?,?,?,?,?,?,?)",
        {generateId("mask"), "regex", "secret-[0-9]+", "<secret>", 1, "log", 20, now, now});

    Json in = {{"access_token", "abc123"}, {"note", "secret-42"}};
    Json display = SensitiveFilter::instance().applyRules(in, "display");
    REQUIRE(display["access_token"] == "<redacted>");
    REQUIRE(display["note"] == "secret-42");

    Json log = SensitiveFilter::instance().applyRules(in, "log");
    REQUIRE(log["note"] == "<secret>");
    REQUIRE(log["access_token"] == "abc123");
    REQUIRE(SensitiveFilter::instance().applyRulesToText("value=secret-99", "display") == "value=secret-99");
    REQUIRE(SensitiveFilter::instance().applyRulesToText("value=secret-99", "log") == "value=<secret>");

    DatabaseManager::instance().close();
    std::error_code ec;
    fs::remove(path, ec);
}
