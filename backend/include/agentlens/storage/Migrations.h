#pragma once
#include <string>

namespace agentlens {

// Applies schema migrations sequentially based on PRAGMA user_version.
// Each version is a self-contained SQL step executed inside its own
// transaction; on failure the step is rolled back and the DB stays at the
// last successfully-applied version.
class Migrations {
public:
    // Returns true on success. Applies any pending migrations up to the target.
    static bool run(std::string& err);
    // Upgrade (or no-op) to a specific target version. Used by tests to verify
    // upgrading a real v1 database to the latest schema.
    static bool runTo(int targetVersion, std::string& err);
    static int currentVersion();
    // The schema version this binary expects.
    static int targetVersion();
};

} // namespace agentlens
