// Polish phase 6: damaged and hand-edited scene files. Each sample scene is corrupted many times with a fixed
// seed (bytes flipped, ranges cut or repeated, stray brackets, numbers swapped for extremes). Loading must fail
// cleanly or give a scene that saves, loads again and runs a few frames without crashing.
#include <ayana/render/RenderWorld.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace ayana;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string mutate(const std::string& in, std::mt19937& rng, bool numbersOnly) {
    std::string s = in;
    const auto pick = [&](usize n) { return n ? std::uniform_int_distribution<usize>(0, n - 1)(rng) : usize{0}; };
    static const char* kTokens[] = {"(", ")", "{", "}", "[", "]", "\"", "@", "#", "entity", "-", "1e999", "-1e999",
                                    "nan", "inf", "-0", "99999999999999999999", "2147483648", "-2147483649", "\n",
                                    "parent 00000000000000000000000000000000", "\\"};
    static const char* kNumbers[] = {"0", "-1", "1e9", "-1e9", "nan", "inf", "-inf", "1e-40", "2147483647",
                                     "-2147483648", "4294967295", "1e30"};
    const int edits = numbersOnly ? 6 : 1 + static_cast<int>(pick(4));
    for (int e = 0; e < edits && !s.empty(); ++e) {
        switch (numbersOnly ? 6 : pick(7)) {
        case 0: s[pick(s.size())] = static_cast<char>(pick(256)); break;
        case 1: { const usize at = pick(s.size()); s.erase(at, std::min<usize>(pick(200) + 1, s.size() - at)); break; }
        case 2: { const usize at = pick(s.size()), n = std::min<usize>(pick(400) + 1, s.size() - at); s.insert(pick(s.size()), s.substr(at, n)); break; }
        case 3: s.insert(pick(s.size()), kTokens[pick(std::size(kTokens))]); break;
        case 4: s.resize(pick(s.size())); break;
        default: { // a number swapped for an extreme
            for (int tries = 0; tries < 50; ++tries) {
                const usize at = pick(s.size());
                if ((s[at] >= '0' && s[at] <= '9') && (at == 0 || s[at - 1] == ' ' || s[at - 1] == '(')) {
                    usize end = at;
                    while (end < s.size() && (std::isdigit(static_cast<unsigned char>(s[end])) || s[end] == '.' || s[end] == 'e' || s[end] == '-')) ++end;
                    s.replace(at, end - at, kNumbers[pick(std::size(kNumbers))]);
                    break;
                }
            }
        }
        }
    }
    return s;
}

} // namespace

TEST_CASE("damaged scene files load cleanly or not at all, and what loads runs") {
    scene::registerReflection();
    const std::string root = AYANA_SOURCE_DIR;
    const char* files[] = {"/samples/Sandbox/Assets/Scenes/Main.scene", "/samples/Sandbox/Assets/Scenes/Physics.scene",
                           "/samples/Sandbox/Assets/Scenes/Effects.scene", "/samples/Sandbox/Assets/Prefabs/Coin.prefab",
                           "/samples/PlatformerCS/Assets/Scenes/Main.scene"};
    const int perFile = std::getenv("AYANA_FUZZ_ROUNDS") ? std::atoi(std::getenv("AYANA_FUZZ_ROUNDS")) : 400;
    int loaded = 0, refused = 0;
    for (const char* rel : files) {
        const std::string original = slurp(root + rel);
        REQUIRE(!original.empty());
        std::mt19937 rng(1234);
        for (int round = 0; round < perFile; ++round) {
            const std::string text = mutate(original, rng, round % 2 == 1); // odd rounds: numbers only, so more of them load
            std::string error;
            std::vector<std::string> warnings;
            std::optional<scene::Scene> s = scene::readScene(text, &error, nullptr, &warnings);
            if (!s) {
                ++refused;
                CHECK_MESSAGE(!error.empty(), rel, " round ", round, ": refused without saying why");
                continue;
            }
            ++loaded;
            const std::string again = scene::writeScene(*s);
            std::optional<scene::Scene> back = scene::readScene(again, &error);
            CHECK_MESSAGE(back.has_value(), rel, " round ", round, ": what it saved doesn't load: ", error);
            render::RenderWorld world;
            for (int f = 0; f < 3; ++f) {
                s->update(1.0f / 60.0f, true);
                s->buildRenderWorld(world, nullptr);
            }
        }
    }
    MESSAGE("loaded ", loaded, ", refused ", refused);
}
