#pragma once

// API keys for Assist's cloud providers (M3-B1, D-197): one per provider, in the OS's own secure store. Keychain
// Services on macOS, the Credential Manager on Windows, the Secret Service on Linux (over D-Bus, with libdbus loaded
// at run time). Where there's no store (a Linux machine without a Secret Service), the key comes from the provider's
// environment variable, which is read and never stored. A key is never written to a project or settings file (D-046).
// Editor-only (D-043).

#include <optional>
#include <string>
#include <string_view>

namespace ayana::editor::assist {

// A provider that needs a key.
struct KeyProvider {
    std::string_view id;     // "openai": the account name in the store
    std::string_view name;   // "OpenAI"
    std::string_view envVar; // "OPENAI_API_KEY"
};
inline constexpr KeyProvider kOpenAIKey{"openai", "OpenAI", "OPENAI_API_KEY"};
inline constexpr KeyProvider kAnthropicKey{"anthropic", "Anthropic", "ANTHROPIC_API_KEY"};

// What a pasted key becomes: trimmed. Sets `error` (and returns "") when it can't be a key: empty, more than one
// line, or too long.
std::string cleanKey(std::string_view pasted, std::string& error);

namespace keystore {

// "Keychain", "Credential Manager" or "Secret Service".
const char* backend();
// False when there's no store to use (Linux without a running Secret Service); then keys come from the environment.
bool available();
// "" when saved; otherwise what went wrong, for the user. Replaces a key already saved for this provider.
std::string save(std::string_view provider, std::string_view key);
// The saved key, or nothing (no key, or the store couldn't be read: `error` says why, if given).
std::optional<std::string> load(std::string_view provider, std::string* error = nullptr);
// "" when it's gone (or there was none).
std::string remove(std::string_view provider);

// The service the keys are filed under: "Ayana Editor". Tests use their own, so they never touch a real key.
void setService(std::string service);
const std::string& service();

} // namespace keystore

// The key to use for a provider: the saved one, else its environment variable.
struct ApiKey {
    enum class Source { None, Store, Environment };
    std::string value;
    Source source = Source::None;
};
ApiKey findApiKey(const KeyProvider& provider);

} // namespace ayana::editor::assist
