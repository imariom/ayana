// Accessibility (TODO 6.9, D-382): colors for color-blind players, captions, and text and UI that grow.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/FontCache.h>
#include <ayana/render/RenderWorld.h>
#include <ayana/scene/Accessibility.h>
#include <ayana/scene/Localization.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Ui.h>
#include <ayana/scripting/ScriptSystem.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <random>
#include <string>

using namespace ayana;
using namespace ayana::scene;
using math::vec3;

namespace {
struct Fresh { // the settings are the process's: each test leaves them as they were
    Fresh() { accessibility() = {}; }
    ~Fresh() { accessibility() = {}; }
};
float apart(vec3 a, vec3 b) { return math::length(a - b); }
vec3 clamped(vec3 c) { return {std::clamp(c.x, 0.0f, 1.0f), std::clamp(c.y, 0.0f, 1.0f), std::clamp(c.z, 0.0f, 1.0f)}; }

struct Fonts { // a project with a font
    std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ayana-accessibility-" + std::to_string(std::random_device{}()));
    assets::AssetDatabase db;
    render::FontCache cache;
    Fonts() {
        std::filesystem::create_directories(dir / "Fonts");
        std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/editor/assets/fonts/Inter-Regular.ttf", dir / "Fonts" / "Inter-Regular.ttf");
        REQUIRE(db.open(dir));
        cache.init(nullptr, &db);
    }
    ~Fonts() {
        cache.shutdown();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

struct Label {
    Scene s;
    Fonts fonts;
    EntityId canvas, label;
    explicit Label(math::vec2 box) {
        canvas = s.create("Canvas");
        UiCanvas c;
        c.scaleMode = UiScaleMode::ConstantPixels;
        s.set(canvas, c);
        label = s.create("Label", canvas);
        UiRect r;
        r.anchorMin = r.anchorMax = r.pivot = {0.0f, 0.0f};
        r.position = {10.0f, 10.0f};
        r.size = box;
        s.set(label, r);
        UiText t;
        t.text = "HHHH";
        t.size = 20.0f;
        t.shadow = false;
        s.set(label, t);
    }
    float height() { // of a letter, as drawn
        render::RenderWorld w;
        updateUi(s, {800, 600}, &w, nullptr, &fonts.cache);
        return w.ui.empty() ? 0.0f : w.ui[0].rect.w;
    }
};
} // namespace

TEST_CASE("accessibility: the filter gives color-blind players back differences they don't see") {
    const vec3 white{1.0f, 1.0f, 1.0f}, gray{0.3f, 0.3f, 0.3f};
    // Pairs that each kind mixes up, of about the same brightness to them.
    struct Pair {
        ColorVision v;
        vec3 first, second;
    };
    const Pair mixedUp[] = {{ColorVision::Protanopia, {0.60f, 0.10f, 0.05f}, {0.08f, 0.175f, 0.05f}},
                            {ColorVision::Deuteranopia, {0.50f, 0.10f, 0.05f}, {0.10f, 0.27f, 0.05f}},
                            {ColorVision::Tritanopia, {0.10f, 0.40f, 0.60f}, {0.10f, 0.55f, 0.26f}}};
    for (const Pair& pair : mixedUp) {
        const ColorVision v = pair.v;
        CAPTURE(nameOf(v));
        const ColorMatrix seen = seenWith(v), help = helping(v);
        for (const vec3& c : {white, gray}) { // grays stay gray, for both
            CHECK(apart(through(seen, c), c) < 0.01f);
            CHECK(apart(through(help, c), c) < 0.01f);
        }
        const float before = apart(clamped(through(seen, pair.first)), clamped(through(seen, pair.second)));
        const float with = apart(clamped(through(seen, clamped(through(help, pair.first)))), clamped(through(seen, clamped(through(help, pair.second)))));
        CHECK(before < apart(pair.first, pair.second) * 0.5f);
        CHECK(with > before * 1.5f);
        CHECK(apart(through(helping(v, 0.0f), pair.first), pair.first) < 1e-5f);
        CHECK((colorVisionFromName(nameOf(v)) == v));
    }
    CHECK((helping(ColorVision::Normal) == kSameColors));
    CHECK_FALSE(colorVisionFromName("red"));
    const ColorMatrix both = after(seenWith(ColorVision::Protanopia), helping(ColorVision::Protanopia));
    const vec3 c{0.2f, 0.5f, 0.7f};
    CHECK(apart(through(both, c), through(seenWith(ColorVision::Protanopia), through(helping(ColorVision::Protanopia), c))) < 1e-5f);
}

TEST_CASE("accessibility: captions stay while they're read, and don't fill the screen") {
    const Fresh fresh;
    Accessibility& a = accessibility();
    a.caption("[a door creaks]", 0.0f);
    REQUIRE(a.shown.size() == 1);
    CHECK(a.shown[0].left == doctest::Approx(1.9f));
    a.update(1.0f);
    a.caption("[a door creaks]", 0.0f); // again: one, from the start
    REQUIRE(a.shown.size() == 1);
    CHECK(a.shown[0].left == doctest::Approx(1.9f));
    a.caption("Run!", 5.0f, "Mia");
    a.caption("", 5.0f);
    CHECK(a.shown.size() == 2);
    a.caption("two", 5.0f);
    a.caption("three", 5.0f, {}, 7);
    REQUIRE(a.shown.size() == Accessibility::kMostCaptions); // the oldest went
    CHECK(a.shown[0].speaker == "Mia");
    a.silence(7);
    CHECK(a.shown.size() == 2);
    a.silence(0); // that's what scripts' own have
    CHECK(a.shown.size() == 2);
    a.update(5.1f);
    CHECK(a.shown.empty());
    CHECK(readingSeconds("a") == 1.5f);
    CHECK(readingSeconds(std::string(1000, 'a')) == 8.0f);
    CHECK(readingSeconds("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9") == doctest::Approx(1.6f)); // ten letters, twenty bytes

    strings().set({{"en", {{"door", "[the door opens]"}}}, {"pt", {{"door", "[a porta abre]"}}}}, "en");
    strings().setLanguage("pt");
    a.caption("door", 1.0f);
    CHECK(a.shown.back().text == "[a porta abre]");
    strings().clear();
}

TEST_CASE("accessibility: texts grow as far as their box lets them, and canvases as a whole") {
    const Fresh fresh;
    Label roomy({400, 200}), tight({75, 30}), narrow({20, 10});
    const float normal = roomy.height();
    REQUIRE(normal > 5.0f);
    accessibility().textScale = 2.0f;
    CHECK(roomy.height() == doctest::Approx(normal * 2.0f).epsilon(0.1));
    const float limited = tight.height();
    CHECK(limited >= normal);
    CHECK(limited < normal * 1.6f);
    CHECK(narrow.height() == normal); // it didn't fit as it was designed: as before
    accessibility().textScale = 0.5f;
    CHECK(roomy.height() == doctest::Approx(normal * 0.5f).epsilon(0.15));
    accessibility().textScale = 1.0f;

    accessibility().uiScale = 1.5f;
    updateUi(roomy.s, {800, 600});
    const UiRect* r = roomy.s.get<UiRect>(roomy.label);
    CHECK(r->screenRect.x == doctest::Approx(15.0f));
    CHECK(r->screenRect.z == doctest::Approx(600.0f));
    CHECK(roomy.s.get<UiCanvas>(roomy.canvas)->area.x == doctest::Approx(800.0f / 1.5f));
    render::RenderWorld world; // the UI Designer shows it as it's designed
    updateUi(roomy.s, {800, 600}, &world, nullptr, &roomy.fonts.cache, roomy.canvas);
    CHECK(roomy.s.get<UiRect>(roomy.label)->screenRect.z == doctest::Approx(400.0f));
}

TEST_CASE("accessibility: captions are drawn at the bottom, over the UI, when they're on") {
    const Fresh fresh;
    Fonts fonts;
    accessibility().caption("one", 5.0f);
    accessibility().caption("two", 5.0f, "Mia");
    render::RenderWorld w;
    drawAccessibility(w, {1920, 1080}, nullptr, &fonts.cache);
    CHECK(w.ui.empty());
    CHECK_FALSE(w.colorFilter);
    accessibility().captions = true;
    drawAccessibility(w, {1920, 1080}, nullptr, &fonts.cache);
    REQUIRE(w.ui.size() == 1 + 7 + 1 + 3); // the newest first: a box and "Mia: two" without its space, a box and "one"
    const math::vec4 low = w.ui[0].rect, high = w.ui[8].rect;
    CHECK(low.y + low.w == doctest::Approx(1080 * 0.93f).epsilon(0.01));
    CHECK(high.y + high.w <= low.y + 1.0f);
    CHECK(low.x + low.z * 0.5f == doctest::Approx(960).epsilon(0.01));
    CHECK(w.ui[0].color.w == doctest::Approx(0.75f));
    const float lineHeight = low.w;
    accessibility().textScale = 2.0f;
    w.clear();
    drawAccessibility(w, {1920, 1080}, nullptr, &fonts.cache);
    CHECK(w.ui[0].rect.w > lineHeight * 1.7f);
    accessibility().caption(std::string(300, 'a') + " " + std::string(300, 'b'), 5.0f); // longer than the screen: nothing breaks
    w.clear();
    drawAccessibility(w, {320, 200}, nullptr, &fonts.cache);
    accessibility().vision = ColorVision::Tritanopia;
    drawAccessibility(w, {1920, 1080}, nullptr, &fonts.cache);
    CHECK(w.colorFilter);
    accessibility().vision = ColorVision::Normal;
    drawAccessibility(w, {1920, 1080}, nullptr, &fonts.cache, ColorVision::Protanopia);
    REQUIRE(w.colorFilter);
    CHECK((*w.colorFilter == seenWith(ColorVision::Protanopia)));
}

TEST_CASE("accessibility: the settings end with the game") {
    const Fresh fresh;
    Scene s;
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    CHECK(lua.execute("accessibility.set_text_scale(1.5)").ok);
    CHECK(lua.execute("captions.show('hello')").ok);
    CHECK_FALSE(lua.execute("accessibility.set_text_scale(9)").ok);
    CHECK(accessibility().textScale == 1.5f);
    CHECK(accessibility().shown.size() == 1);
    lua.shutdown();
    CHECK(accessibility().textScale == 1.0f);
    CHECK(accessibility().shown.empty());
}
