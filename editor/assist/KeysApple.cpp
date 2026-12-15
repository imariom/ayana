// API keys on macOS: Keychain Services, as generic passwords in the login keychain (D-197).

#include "Keys.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace ayana::editor::assist::keystore {

namespace {

// Owns a Core Foundation object.
template <typename T> struct Ref {
    T ref = nullptr;
    ~Ref() {
        if (ref) CFRelease(ref);
    }
};

CFStringRef string(std::string_view s) {
    return CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(s.data()), static_cast<CFIndex>(s.size()),
                                   kCFStringEncodingUTF8, false);
}

std::string message(OSStatus status) {
    Ref<CFStringRef> text{SecCopyErrorMessageString(status, nullptr)};
    char buffer[512] = {};
    if (text.ref && CFStringGetCString(text.ref, buffer, sizeof(buffer), kCFStringEncodingUTF8))
        return std::string("The keychain said: ") + buffer;
    return "The keychain failed (error " + std::to_string(status) + ").";
}

// The query that finds this provider's item.
CFMutableDictionaryRef query(std::string_view provider, Ref<CFStringRef>& svc, Ref<CFStringRef>& account) {
    svc.ref = string(service());
    account.ref = string(provider);
    CFMutableDictionaryRef q =
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, svc.ref);
    CFDictionarySetValue(q, kSecAttrAccount, account.ref);
    return q;
}

} // namespace

const char* backend() { return "Keychain"; }
bool available() { return true; }

std::string save(std::string_view provider, std::string_view key) {
    Ref<CFStringRef> svc, account;
    Ref<CFMutableDictionaryRef> q{query(provider, svc, account)};
    Ref<CFDataRef> data{CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(key.data()), static_cast<CFIndex>(key.size()))};
    Ref<CFMutableDictionaryRef> update{
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks)};
    CFDictionarySetValue(update.ref, kSecValueData, data.ref);
    OSStatus status = SecItemUpdate(q.ref, update.ref);
    if (status == errSecItemNotFound) {
        const std::string labelText = service() + ": " + std::string(provider) + " API key";
        Ref<CFStringRef> label{string(labelText)};
        CFDictionarySetValue(q.ref, kSecAttrLabel, label.ref);
        CFDictionarySetValue(q.ref, kSecValueData, data.ref);
        status = SecItemAdd(q.ref, nullptr);
    }
    return status == errSecSuccess ? std::string() : message(status);
}

std::optional<std::string> load(std::string_view provider, std::string* error) {
    Ref<CFStringRef> svc, account;
    Ref<CFMutableDictionaryRef> q{query(provider, svc, account)};
    CFDictionarySetValue(q.ref, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q.ref, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(q.ref, &result);
    Ref<CFTypeRef> owned{result};
    if (status == errSecItemNotFound) return std::nullopt;
    if (status != errSecSuccess || !result || CFGetTypeID(result) != CFDataGetTypeID()) {
        if (error) *error = message(status);
        return std::nullopt;
    }
    const auto data = static_cast<CFDataRef>(result);
    return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), static_cast<size_t>(CFDataGetLength(data)));
}

std::string remove(std::string_view provider) {
    Ref<CFStringRef> svc, account;
    Ref<CFMutableDictionaryRef> q{query(provider, svc, account)};
    const OSStatus status = SecItemDelete(q.ref);
    return status == errSecSuccess || status == errSecItemNotFound ? std::string() : message(status);
}

} // namespace ayana::editor::assist::keystore
