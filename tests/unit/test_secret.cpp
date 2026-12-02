#include <catch.hpp>
#include "agentlens/security/SecretManager.h"

using namespace agentlens;

TEST_CASE("SecretManager encrypt/decrypt round trip", "[secret]") {
    std::string plain = "sk-test-1234567890abcdef";
    std::string enc = SecretManager::instance().encrypt(plain);
    REQUIRE_FALSE(enc.empty());
    REQUIRE(enc != plain); // must not store plaintext
    REQUIRE(SecretManager::instance().isEncrypted(enc));

    std::string dec = SecretManager::instance().decrypt(enc);
    REQUIRE(dec == plain);
}

TEST_CASE("SecretManager refuses to decrypt non-enveloped input", "[secret]") {
    // A raw value that is not DPAPI-wrapped must not be silently returned.
    REQUIRE_FALSE(SecretManager::instance().isEncrypted("plain-text-key"));
    REQUIRE(SecretManager::instance().decrypt("plain-text-key").empty());
}

TEST_CASE("SecretManager empty input handling", "[secret]") {
    REQUIRE(SecretManager::instance().encrypt("").empty());
    REQUIRE(SecretManager::instance().decrypt("").empty());
}

TEST_CASE("SecretManager mask hides the middle", "[secret]") {
    std::string masked = SecretManager::instance().mask("sk-abcdefghijklmnop");
    REQUIRE(masked.find("sk-a") == 0);
    REQUIRE(masked.find("mnop") != std::string::npos);
    REQUIRE(masked.find("efghijkl") == std::string::npos);
}
