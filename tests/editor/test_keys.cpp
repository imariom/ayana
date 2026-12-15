// Assist's API keys (M3-B1, D-197): what a pasted key becomes, the OS's store (under a test service name, so a real
// key is never touched), and the environment as the fallback.

#include "assist/Keys.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

using namespace ayana::editor::assist;

namespace {

void setEnv(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

// The store, under a service of its own for the test's length.
struct TestService {
    TestService() { keystore::setService("Ayana Editor Tests"); }
    ~TestService() { keystore::setService("Ayana Editor"); }
};

} // namespace

TEST_CASE("keys: a pasted key is trimmed; what can't be a key says why") {
    std::string error;
    CHECK(cleanKey("  sk-test-123 \n", error) == "sk-test-123");
    CHECK(error.empty());
    CHECK(cleanKey("   ", error).empty());
    CHECK(error == "The key is empty.");
    CHECK(cleanKey("sk-one\nsk-two", error).empty());
    CHECK(error.find("more than one line") != std::string::npos);
    CHECK(cleanKey(std::string(5000, 'k'), error).empty());
}

TEST_CASE("keys: the OS's store saves, replaces and removes a key") {
    const TestService service;
    MESSAGE("key store: " << std::string(keystore::backend()) << std::string(keystore::available() ? "" : " (not available)"));
    if (!keystore::available()) return; // Linux without a Secret Service: the environment test below covers it
    constexpr std::string_view provider = "ayana-test";
    CHECK(keystore::remove(provider).empty()); // nothing there is fine
    CHECK_FALSE(keystore::load(provider));

    REQUIRE(keystore::save(provider, "sk-first") == "");
    CHECK(keystore::load(provider) == std::optional<std::string>("sk-first"));
    REQUIRE(keystore::save(provider, "sk-second") == ""); // replaces, never two
    CHECK(keystore::load(provider) == std::optional<std::string>("sk-second"));
    CHECK(keystore::remove(provider).empty());
    CHECK_FALSE(keystore::load(provider));
}

TEST_CASE("keys: the saved key comes first, then the environment variable") {
    const TestService service;
    constexpr KeyProvider provider{"ayana-test-env", "Test", "AYANA_TEST_API_KEY"};
    keystore::remove(provider.id);

    setEnv("AYANA_TEST_API_KEY", nullptr);
    CHECK(findApiKey(provider).source == ApiKey::Source::None);

    setEnv("AYANA_TEST_API_KEY", " sk-from-env ");
    ApiKey key = findApiKey(provider);
    CHECK(key.source == ApiKey::Source::Environment);
    CHECK(key.value == "sk-from-env");

    if (keystore::available()) {
        REQUIRE(keystore::save(provider.id, "sk-saved") == "");
        key = findApiKey(provider);
        CHECK(key.source == ApiKey::Source::Store);
        CHECK(key.value == "sk-saved");
        CHECK(keystore::remove(provider.id).empty());
    }
    setEnv("AYANA_TEST_API_KEY", nullptr);
}
