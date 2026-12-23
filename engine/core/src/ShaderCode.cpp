#include "ayana/core/ShaderCode.h"

#include <map>
#include <memory>
#include <mutex>

namespace ayana::shaders {
namespace {

struct Registry {
    std::mutex mutex;
    std::map<std::string, std::shared_ptr<const std::vector<u8>>, std::less<>> current;
    // Every replacement is kept: a pipeline made from one may still be asked for its span. They're development builds'
    // few shaders, edited by hand.
    std::vector<std::shared_ptr<const std::vector<u8>>> kept;
};

Registry& registry() {
    static Registry r;
    return r;
}

std::string key(std::string_view module, std::string_view target) {
    std::string k(module);
    k += '/';
    k += target;
    return k;
}

} // namespace

std::span<const u8> code(std::string_view module, std::string_view target, std::span<const u8> embedded) {
    Registry& r = registry();
    std::scoped_lock lock(r.mutex);
    if (r.current.empty()) return embedded; // as in every game
    const auto it = r.current.find(key(module, target));
    return it == r.current.end() ? embedded : std::span<const u8>(*it->second);
}

void replace(std::string_view module, std::string_view target, std::vector<u8> bytes) {
    Registry& r = registry();
    std::scoped_lock lock(r.mutex);
    if (bytes.empty()) {
        r.current.erase(key(module, target));
        return;
    }
    auto shared = std::make_shared<const std::vector<u8>>(std::move(bytes));
    r.kept.push_back(shared);
    r.current[key(module, target)] = std::move(shared);
}

std::vector<u8> replacement(std::string_view module, std::string_view target) {
    Registry& r = registry();
    std::scoped_lock lock(r.mutex);
    const auto it = r.current.find(key(module, target));
    return it == r.current.end() ? std::vector<u8>{} : *it->second;
}

} // namespace ayana::shaders
