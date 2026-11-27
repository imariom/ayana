#include "ayana/platform/Platform.h"

#include "ayana/core/Log.h"

#include <utility>

namespace ayana::platform {

namespace {
struct Entry {
    std::string name;
    PlatformFactory factory;
};
std::vector<Entry>& registry() {
    static std::vector<Entry> entries;
    return entries;
}
} // namespace

void registerPlatform(std::string_view name, PlatformFactory factory) {
    registry().push_back({std::string(name), factory});
}

std::unique_ptr<Platform> createPlatform(std::string_view name) {
    for (const Entry& e : registry()) {
        if (name.empty() || e.name == name) return e.factory();
    }
    log::error("No platform backend named '{}' is registered", name);
    return nullptr;
}

std::vector<std::string> registeredPlatforms() {
    std::vector<std::string> names;
    for (const Entry& e : registry()) names.push_back(e.name);
    return names;
}

} // namespace ayana::platform
