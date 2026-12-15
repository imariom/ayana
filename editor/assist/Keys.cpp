#include "Keys.h"

#include <cstdlib>

namespace ayana::editor::assist {

std::string cleanKey(std::string_view pasted, std::string& error) {
    constexpr std::string_view space = " \t\r\n";
    const auto first = pasted.find_first_not_of(space);
    if (first == std::string_view::npos) {
        error = "The key is empty.";
        return {};
    }
    const std::string_view key = pasted.substr(first, pasted.find_last_not_of(space) - first + 1);
    if (key.find_first_of("\r\n") != std::string_view::npos) {
        error = "The key has more than one line. Paste just the key.";
        return {};
    }
    if (key.size() > 4096) {
        error = "That's too long to be a key.";
        return {};
    }
    error.clear();
    return std::string(key);
}

namespace keystore {

namespace {
std::string& serviceName() {
    static std::string name = "Ayana Editor";
    return name;
}
} // namespace

void setService(std::string service) { serviceName() = std::move(service); }
const std::string& service() { return serviceName(); }

} // namespace keystore

ApiKey findApiKey(const KeyProvider& provider) {
    if (keystore::available())
        if (std::optional<std::string> key = keystore::load(provider.id); key && !key->empty())
            return {std::move(*key), ApiKey::Source::Store};
    const std::string var(provider.envVar);
    if (const char* env = std::getenv(var.c_str()); env && *env) {
        std::string error;
        if (std::string key = cleanKey(env, error); !key.empty()) return {std::move(key), ApiKey::Source::Environment};
    }
    return {};
}

} // namespace ayana::editor::assist
