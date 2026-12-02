#include "agentlens/security/SecretManager.h"
#include "agentlens/utils/StringUtil.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace agentlens {

static const char* kPrefix = "dpapi:v1:";

SecretManager& SecretManager::instance() {
    static SecretManager inst;
    return inst;
}

bool SecretManager::isEncrypted(const std::string& stored) const {
    return stored.rfind(kPrefix, 0) == 0;
}

#ifdef _WIN32
std::string SecretManager::encrypt(const std::string& plaintext) {
    if (plaintext.empty()) return "";
    DATA_BLOB in;
    in.pbData = (BYTE*)plaintext.data();
    in.cbData = (DWORD)plaintext.size();
    DATA_BLOB out;
    if (!CryptProtectData(&in, L"AgentLens Secret", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return "";
    }
    std::string enc((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return std::string(kPrefix) + base64Encode(enc);
}

std::string SecretManager::decrypt(const std::string& stored) {
    if (stored.empty()) return "";
    if (!isEncrypted(stored)) return ""; // refuse to silently pass through
    std::string b64 = stored.substr(std::string(kPrefix).size());
    std::string raw = base64Decode(b64);
    if (raw.empty()) return "";
    DATA_BLOB in;
    in.pbData = (BYTE*)raw.data();
    in.cbData = (DWORD)raw.size();
    DATA_BLOB out;
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return "";
    }
    std::string dec((const char*)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return dec;
}
#else
// Non-Windows: documented limited protection (see SECURITY.md). Uses an
// obfuscation envelope; NOT a substitute for a real keychain. Kept so the code
// builds and the interface stays cross-platform.
std::string SecretManager::encrypt(const std::string& plaintext) {
    if (plaintext.empty()) return "";
    std::string x = plaintext;
    for (size_t i = 0; i < x.size(); ++i) x[i] = (char)(x[i] ^ 0x5A);
    return std::string(kPrefix) + base64Encode(x);
}

std::string SecretManager::decrypt(const std::string& stored) {
    if (!isEncrypted(stored)) return "";
    std::string raw = base64Decode(stored.substr(std::string(kPrefix).size()));
    for (size_t i = 0; i < raw.size(); ++i) raw[i] = (char)(raw[i] ^ 0x5A);
    return raw;
}
#endif

std::string SecretManager::mask(const std::string& plaintext) const {
    return maskSecret(plaintext);
}

} // namespace agentlens
