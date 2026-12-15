// API keys on Windows: the Credential Manager, as generic credentials "Ayana Editor/<provider>" (D-197).

#include "Keys.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>

#include <format>

namespace ayana::editor::assist::keystore {

namespace {

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring target(std::string_view provider) { return widen(service() + "/" + std::string(provider)); }

std::string message(DWORD code) { return std::format("The Credential Manager failed (error {}).", code); }

} // namespace

const char* backend() { return "Credential Manager"; }
bool available() { return true; }

std::string save(std::string_view provider, std::string_view key) {
    std::wstring name = target(provider);
    std::wstring user = widen(provider);
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = name.data();
    cred.UserName = user.data();
    cred.CredentialBlobSize = static_cast<DWORD>(key.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(key.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&cred, 0) ? std::string() : message(GetLastError());
}

std::optional<std::string> load(std::string_view provider, std::string* error) {
    const std::wstring name = target(provider);
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &cred)) {
        const DWORD code = GetLastError();
        if (code != ERROR_NOT_FOUND && error) *error = message(code);
        return std::nullopt;
    }
    std::string key(reinterpret_cast<const char*>(cred->CredentialBlob), cred->CredentialBlobSize);
    CredFree(cred);
    return key;
}

std::string remove(std::string_view provider) {
    const std::wstring name = target(provider);
    if (CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0)) return {};
    const DWORD code = GetLastError();
    return code == ERROR_NOT_FOUND ? std::string() : message(code);
}

} // namespace ayana::editor::assist::keystore
