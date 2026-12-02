#pragma once
#include <string>

namespace agentlens {

// Platform credential protection. On Windows uses DPAPI (user scope) so that
// encrypted blobs are only decryptable by the same OS user. Cross-platform
// implementations can be swapped in without changing callers.
class SecretManager {
public:
    static SecretManager& instance();

    // Encrypt plaintext into a storable string (base64 of DPAPI blob with a
    // "dpapi:v1:" prefix). Returns empty string on failure.
    std::string encrypt(const std::string& plaintext);

    // Decrypt a stored string. Returns empty on failure.
    std::string decrypt(const std::string& stored);

    // Returns true if the stored value appears to be an encrypted blob.
    bool isEncrypted(const std::string& stored) const;

    // Mask a secret for display: "sk-a****1234".
    std::string mask(const std::string& plaintext) const;

private:
    SecretManager() = default;
};

} // namespace agentlens
