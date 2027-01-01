// Game UI: layout, canvas scaling and the quads images and text become (polish 3.2, D-102). No GPU.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/FontCache.h>
#include <ayana/render/RenderWorld.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Accessibility.h>
#include <ayana/scene/Ui.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <random>
#include <string>

using namespace ayana;
using namespace ayana::scene;
using math::vec2;
using math::vec4;

namespace {

bool near(vec4 a, vec4 b) {
    for (int i = 0; i < 4; ++i)
        if (std::abs(a[i] - b[i]) > 0.01f) return false;
    return true;
}

UiRect rect(vec2 anchorMin, vec2 anchorMax, vec2 pivot, vec2 position, vec2 size) {
    UiRect r;
    r.anchorMin = anchorMin;
    r.anchorMax = anchorMax;
    r.pivot = pivot;
    r.position = position;
    r.size = size;
    return r;
}

} // namespace

TEST_CASE("ui: anchors, pivot and stretching") {
    const vec4 parent{100, 50, 800, 600};
    // Anchored to the center, pivot in the middle.
    CHECK(near(layoutRect(rect({.5f, .5f}, {.5f, .5f}, {.5f, .5f}, {0, 0}, {200, 100}), parent), {400, 300, 200, 100}));
    // The top-left corner, pivot top-left, 10 right and 20 down.
    CHECK(near(layoutRect(rect({0, 0}, {0, 0}, {0, 0}, {10, 20}, {50, 40}), parent), {110, 70, 50, 40}));
    // The bottom-right corner, pivot bottom-right, moved in by 10.
    CHECK(near(layoutRect(rect({1, 1}, {1, 1}, {1, 1}, {-10, -10}, {50, 40}), parent), {840, 600, 50, 40}));
    // Stretched across: size is the difference; full stretch with size 0 fills the parent.
    CHECK(near(layoutRect(rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}), parent), parent));
    CHECK(near(layoutRect(rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {-40, -20}), parent), {120, 60, 760, 580}));
    // A bar along the top: stretched in x, fixed height, pinned to the top.
    CHECK(near(layoutRect(rect({0, 0}, {1, 0}, {.5f, 0}, {0, 0}, {0, 64}), parent), {100, 50, 800, 64}));
}

TEST_CASE("ui: canvas scale for each mode") {
    UiCanvas c;
    c.resolution = {1920, 1080};
    CHECK(canvasScale(c, {1920, 1080}) == doctest::Approx(1));
    CHECK(canvasScale(c, {3840, 2160}) == doctest::Approx(2));
    c.match = 0;
    CHECK(canvasScale(c, {960, 2000}) == doctest::Approx(0.5f)); // by width
    c.match = 1;
    CHECK(canvasScale(c, {960, 2160}) == doctest::Approx(2)); // by height
    c.match = 0.5f;
    CHECK(canvasScale(c, {3840, 540}) == doctest::Approx(1)); // 2x and 0.5x meet at 1x
    c.scaleMode = UiScaleMode::WholeSteps;
    c.resolution = {320, 180};
    CHECK(canvasScale(c, {1500, 840}) == doctest::Approx(4));
    CHECK(canvasScale(c, {200, 100}) == doctest::Approx(1)); // never below 1
    c.scaleMode = UiScaleMode::ConstantPixels;
    CHECK(canvasScale(c, {1500, 840}) == doctest::Approx(1));
}

TEST_CASE("ui: layout through the Hierarchy, inactive and disabled elements, canvas order") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    s.set<UiCanvas>(canvas); // 1920 x 1080
    const EntityId panel = s.create("Panel", canvas);
    s.set(panel, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {400, 300}));
    s.set<UiImage>(panel);
    const EntityId child = s.create("Child", panel);
    s.set(child, rect({1, 1}, {1, 1}, {1, 1}, {0, 0}, {50, 50}));
    s.set<UiImage>(child);
    const EntityId outside = s.create("Not UI"); // not under a canvas: never laid out
    s.set<UiRect>(outside);
    s.set<UiImage>(outside);

    render::RenderWorld world;
    updateUi(s, {3840, 2160}, &world); // scale 2
    CHECK(s.get<UiCanvas>(canvas)->scale == doctest::Approx(2));
    CHECK(near(s.get<UiRect>(panel)->rect, {100, 100, 400, 300}));
    CHECK(near(s.get<UiRect>(child)->rect, {450, 350, 50, 50}));
    CHECK(near(s.get<UiRect>(child)->screenRect, {900, 700, 100, 100}));
    REQUIRE(world.ui.size() == 2); // panel, then child: Hierarchy order
    CHECK(near(world.ui[0].rect, {200, 200, 800, 600}));
    CHECK(near(world.ui[1].rect, {900, 700, 100, 100}));

    world.clear();
    s.get<UiImage>(panel)->enabled = false; // the image goes, its child stays
    updateUi(s, {3840, 2160}, &world);
    CHECK(world.ui.size() == 1);
    world.clear();
    s.info(panel).active = false; // the element and everything under it
    updateUi(s, {3840, 2160}, &world);
    CHECK(world.ui.empty());
    s.info(panel).active = true;
    s.get<UiImage>(panel)->enabled = true;

    // A second canvas with a lower order draws first, whatever its Hierarchy place.
    const EntityId back = s.create("Back Canvas");
    UiCanvas behind;
    behind.order = -1;
    behind.scaleMode = UiScaleMode::ConstantPixels;
    s.set(back, behind);
    const EntityId bg = s.create("Background", back);
    s.set(bg, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    UiImage bgImage;
    bgImage.color = {0, 0, 0, 1};
    s.set(bg, bgImage);
    world.clear();
    updateUi(s, {3840, 2160}, &world);
    REQUIRE(world.ui.size() == 3);
    CHECK(near(world.ui[0].rect, {0, 0, 3840, 2160}));
    CHECK(world.ui[0].color.x == 0.0f);
    // Colors are sRGB as picked; quads carry linear values.
    UiImage& grey = *s.get<UiImage>(panel);
    grey.color = {0.5f, 0.5f, 0.5f, 0.5f};
    world.clear();
    updateUi(s, {3840, 2160}, &world);
    CHECK(world.ui[1].color.x == doctest::Approx(0.214f).epsilon(0.01));
    CHECK(world.ui[1].color.w == doctest::Approx(0.5f));
    // A disabled canvas draws nothing, but is still laid out.
    s.get<UiCanvas>(canvas)->enabled = false;
    world.clear();
    updateUi(s, {3840, 2160}, &world);
    CHECK(world.ui.size() == 1);
}

namespace {

// A project with a 30 x 30 texture and Inter.
struct Project {
    std::filesystem::path dir;
    assets::AssetDatabase db;
    Project() {
        dir = std::filesystem::temp_directory_path() / ("ayana-ui-test-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(dir / "Fonts");
        std::filesystem::create_directories(dir / "UI");
        std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/editor/assets/fonts/Inter-Regular.ttf",
                                   dir / "Fonts" / "Inter-Regular.ttf");
        REQUIRE(db.open(dir));
    }
    ~Project() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    Project(const Project&) = delete;
    Project& operator=(const Project&) = delete;
};

} // namespace

TEST_CASE("ui: filled images, and text through the project's default font") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId bar = s.create("Bar", canvas);
    s.set(bar, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {200, 20}));
    UiImage fill;
    fill.mode = UiImageMode::Filled;
    fill.fill = 0.25f;
    s.set(bar, fill);
    render::RenderWorld world;
    updateUi(s, {800, 600}, &world);
    REQUIRE(world.ui.size() == 1);
    CHECK(near(world.ui[0].rect, {0, 0, 50, 20}));
    s.get<UiImage>(bar)->fillDirection = UiFillDirection::RightToLeft;
    world.clear();
    updateUi(s, {800, 600}, &world);
    CHECK(near(world.ui[0].rect, {150, 0, 50, 20}));

    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    const EntityId label = s.create("Label", canvas);
    s.set(label, rect({0, 0}, {0, 0}, {0, 0}, {10, 300}, {400, 100}));
    UiText t;
    t.text = "Hi there";
    t.size = 40;
    t.shadowColor = {0, 0, 0, 1};
    s.set(label, t);
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    REQUIRE(world.ui.size() == 1 + 7 * 2); // the bar, then 7 glyphs twice (shadow first)
    const render::UiQuad& shadowH = world.ui[1];
    const render::UiQuad& h = world.ui[8];
    CHECK(shadowH.rect.x - h.rect.x == doctest::Approx(2)); // the shadow, offset by (2, 2)
    CHECK(h.rect.x >= 10);
    CHECK(h.rect.y > 300);
    CHECK(h.rect.y < 340);
    CHECK(h.rect.x == std::round(h.rect.x)); // whole pixels
    CHECK((h.filter == render::SpriteFilter::Linear));
    fonts.shutdown();
}

#include <ayana/scripting/ScriptSystem.h>

TEST_CASE("ui: scripts change text, images and visibility like any component") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    s.set<UiCanvas>(canvas);
    const EntityId score = s.create("Score", canvas);
    s.set<UiRect>(score);
    s.set<UiText>(score);
    const EntityId bar = s.create("Bar", canvas);
    s.set<UiRect>(bar);
    s.set<UiImage>(bar);
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) { return std::nullopt; });
    for (const char* line : {"scene.find('Score').UiText.text = 'Score: 12'", "scene.find('Bar').UiImage.fill = 0.5",
                             "scene.find('Bar').UiImage.mode = 'Filled'", "scene.find('Score').UiRect.position = vec(4, 8)",
                             "scene.find('Bar').active = false"})
        CHECK_MESSAGE(lua.execute(line).ok, line);
    CHECK(s.get<UiText>(score)->text == "Score: 12");
    CHECK(s.get<UiImage>(bar)->fill == 0.5f);
    CHECK((s.get<UiImage>(bar)->mode == UiImageMode::Filled));
    CHECK(s.get<UiRect>(score)->position.y == 8.0f);
    CHECK_FALSE(s.info(bar).active);
    // Laid out already: a script can read where an element is.
    updateUi(s, {1920, 1080});
    CHECK(lua.execute("scene.find('Score').UiRect.rect.z").text == "100");
}

#include <ayana/scene/Prefab.h>
#include <ayana/scene/SceneFile.h>

TEST_CASE("ui: documents are placed like prefabs, keep overrides, follow changes, and nest") {
    registerReflection();
    Project p;
    const auto save = [&](const Scene& s, const char* path) {
        std::string error;
        REQUIRE_MESSAGE(saveSceneFile(s, p.db.absolutePath(path), &error, &p.db), error);
        p.db.refresh();
    };
    // A button document, and a menu document holding two of them.
    Scene button = makeUiDocument("Button");
    const EntityId buttonRoot = button.roots().front();
    CHECK(button.has<UiCanvas>(buttonRoot));
    const EntityId label = button.create("Label", buttonRoot);
    button.set(label, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    UiText caption;
    caption.text = "Button";
    caption.size = 24;
    button.set(label, caption);
    save(button, "UI/Button.ui");
    CHECK((p.db.find("UI/Button.ui")->type == assets::AssetType::Ui));
    CHECK(assets::isPrefabLike(assets::AssetType::Ui));

    PrefabLibrary lib(&p.db);
    Scene menu = makeUiDocument("Menu");
    const EntityId menuRoot = menu.roots().front();
    for (const char* name : {"Play", "Quit"}) {
        const EntityId b = instantiatePrefab(menu, *lib.get("UI/Button.ui"), "UI/Button.ui", menuRoot);
        menu.info(b).name = name;
        // Inside another document the root is an element: placed by its rect, here 300 x 60 at the top-left.
        *menu.get<UiRect>(b) = rect({0, 0}, {0, 0}, {0, 0}, {0, name[0] == 'P' ? 0.0f : 80.0f}, {300, 60});
    }
    save(menu, "UI/Menu.ui");

    // The menu in a level; the Quit button's text overridden there.
    Scene level("Level");
    const EntityId placed = instantiatePrefab(level, *lib.get("UI/Menu.ui"), "UI/Menu.ui", kNoEntity);
    REQUIRE(placed != kNoEntity);
    EntityId quitLabel = kNoEntity;
    for (const EntityId e : level.all())
        if (level.name(e) == "Label" && level.name(level.parent(e)) == "Quit") quitLabel = e;
    REQUIRE(quitLabel != kNoEntity);
    level.get<UiText>(quitLabel)->text = "Leave";
    const Guid quitGuid = level.guid(quitLabel);
    std::string error;
    const std::string text = writeScene(level, &p.db, &lib);
    CHECK(text.find("prefab @") != std::string::npos); // saved as the document plus overrides

    // The document changes: the label's size follows everywhere, the overridden text stays.
    Scene changed = *lib.get("UI/Button.ui");
    for (const EntityId e : changed.all())
        if (UiText* t = changed.get<UiText>(e)) t->size = 30;
    save(changed, "UI/Button.ui");
    lib.forget("UI/Button.ui");
    lib.forget("UI/Menu.ui");
    std::optional<Scene> again = readScene(text, &error, &p.db, nullptr, &lib);
    REQUIRE_MESSAGE(again, error);
    const EntityId quitAgain = again->find(quitGuid);
    REQUIRE(quitAgain != kNoEntity);
    CHECK(again->get<UiText>(quitAgain)->text == "Leave");
    CHECK(again->get<UiText>(quitAgain)->size == 30);
    usize labels = 0;
    for (const EntityId e : again->all())
        if (const UiText* t = again->get<UiText>(e)) {
            ++labels;
            CHECK(t->size == 30);
        }
    CHECK(labels == 2);

    // Layout: the placed menu is a canvas; the nested buttons are elements.
    render::RenderWorld world;
    updateUi(*again, {1920, 1080}, &world);
    const EntityId quitButton = again->parent(quitAgain);
    CHECK(near(again->get<UiRect>(quitButton)->rect, {0, 80, 300, 60}));
    CHECK(near(again->get<UiRect>(quitAgain)->rect, {0, 80, 300, 60}));
    CHECK(near(again->get<UiRect>(again->find(again->guid(placed)))->rect, {0, 0, 1920, 1080}));
}

TEST_CASE("ui: anchor presets keep the element where it is") {
    const vec4 parent{0, 0, 1000, 500};
    UiRect r = rect({.5f, .5f}, {.5f, .5f}, {.5f, .5f}, {100, 50}, {200, 80});
    const vec4 before = layoutRect(r, parent);
    for (const AnchorPreset& p : anchorPresets()) {
        setAnchors(r, parent, p.min, p.max, p.pivot);
        CHECK_MESSAGE(near(layoutRect(r, parent), before), p.name);
        CHECK(matchingPreset(r) == &p);
    }
    // Stretched across with the same rectangle, then the parent grows: it grows too.
    setAnchors(r, parent, {0, 0}, {1, 1}, {.5f, .5f});
    const vec4 wider = layoutRect(r, {0, 0, 1200, 500});
    CHECK(wider.z == doctest::Approx(before.z + 200));
    r.anchorMin = {0.3f, 0.3f};
    CHECK(matchingPreset(r) == nullptr);
}

TEST_CASE("ui: rows, columns and grids") {
    UiLayout row;
    row.spacing = 10;
    row.padding = {5, 5, 5, 5};
    const std::vector<vec2> sizes{{100, 40}, {50, 20}, {30, 60}};
    // Start, centered across.
    std::vector<vec4> r = layoutChildren(row, {0, 0, 400, 100}, sizes);
    CHECK(near(r[0], {5, 30, 100, 40}));
    CHECK(near(r[1], {115, 40, 50, 20}));
    CHECK(near(r[2], {175, 20, 30, 60}));
    CHECK(layoutContentSize(row, sizes) == vec2{100 + 50 + 30 + 20 + 10, 60 + 10});
    // Centered along, stretched across.
    row.justify = UiAlign::Center;
    row.align = UiAlign::Stretch;
    r = layoutChildren(row, {0, 0, 400, 100}, sizes);
    CHECK(r[0].x == doctest::Approx(5 + (390 - 200) / 2.0f));
    CHECK(r[1].y == doctest::Approx(5));
    CHECK(r[1].w == doctest::Approx(90));
    row.justify = UiAlign::End;
    CHECK(layoutChildren(row, {0, 0, 400, 100}, sizes)[2].x + 30 == doctest::Approx(395));
    // Stretch along: equal shares.
    row.justify = UiAlign::Stretch;
    r = layoutChildren(row, {0, 0, 400, 100}, sizes);
    for (const vec4& x : r) CHECK(x.z == doctest::Approx((390 - 20) / 3.0f));
    CHECK(r[2].x + r[2].z == doctest::Approx(395));

    UiLayout column;
    column.mode = UiLayoutMode::Column;
    column.spacing = 4;
    column.align = UiAlign::Start;
    r = layoutChildren(column, {10, 20, 200, 300}, sizes);
    CHECK(near(r[0], {10, 20, 100, 40}));
    CHECK(near(r[1], {10, 64, 50, 20}));
    CHECK(near(r[2], {10, 88, 30, 60}));

    UiLayout grid;
    grid.mode = UiLayoutMode::Grid;
    grid.columns = 2;
    grid.cellSize = {64, 32};
    grid.spacing = 8;
    grid.align = UiAlign::Start;
    r = layoutChildren(grid, {0, 0, 500, 500}, {{1, 1}, {1, 1}, {1, 1}});
    CHECK(near(r[0], {0, 0, 64, 32}));
    CHECK(near(r[1], {72, 0, 64, 32}));
    CHECK(near(r[2], {0, 40, 64, 32}));
    CHECK(layoutContentSize(grid, {{1, 1}, {1, 1}, {1, 1}}) == vec2{136, 72});
}

TEST_CASE("ui: a layout places its children in the scene; inactive ones take no room; fit content") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId bar = s.create("Bar", canvas);
    s.set(bar, rect({0, 0}, {0, 0}, {0, 0}, {10, 10}, {999, 999}));
    UiLayout l;
    l.spacing = 4;
    l.padding = {2, 2, 2, 2};
    l.align = UiAlign::Start;
    l.fitContent = true;
    s.set(bar, l);
    std::vector<EntityId> hearts;
    for (int i = 0; i < 4; ++i) {
        hearts.push_back(s.create("Heart", bar));
        s.set(hearts.back(), rect({.5f, .5f}, {.5f, .5f}, {.5f, .5f}, {500, 500}, {20, 20})); // anchors ignored
    }
    s.info(hearts[1]).active = false;
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(bar)->rect, {10, 10, 2 + 20 * 3 + 4 * 2 + 2, 24}));
    CHECK(near(s.get<UiRect>(hearts[0])->rect, {12, 12, 20, 20}));
    CHECK(near(s.get<UiRect>(hearts[2])->rect, {36, 12, 20, 20}));
    CHECK(near(s.get<UiRect>(hearts[3])->rect, {60, 12, 20, 20}));
    CHECK(drivenByLayout(s, hearts[0]));
    CHECK_FALSE(drivenByLayout(s, bar));
    // Switched off, the layout lets the anchors decide again.
    s.get<UiLayout>(bar)->enabled = false;
    updateUi(s, {800, 600});
    // The bar's center (509.5) + 500, less half the size.
    CHECK(near(s.get<UiRect>(hearts[0])->rect, {999.5f, 999.5f, 20, 20}));
    CHECK(near(s.get<UiRect>(bar)->rect, {10, 10, 999, 999}));
}

namespace {
UiInput at(vec2 p, bool down, bool pressed, bool released) {
    UiInput in;
    in.pointerInside = true;
    in.pointer = p;
    in.down = down;
    in.pressed = pressed;
    in.released = released;
    return in;
}
} // namespace

TEST_CASE("ui: buttons: hover, press, click on release, disabled, and what's on top") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const auto button = [&](const char* name, vec2 pos) {
        const EntityId b = s.create(name, canvas);
        s.set(b, rect({0, 0}, {0, 0}, {0, 0}, pos, {100, 40}));
        s.set<UiImage>(b);
        s.set<UiButton>(b);
        // A label over it: a click on the label is the button's.
        const EntityId label = s.create("Label", b);
        s.set(label, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
        s.set<UiText>(label);
        return b;
    };
    const EntityId play = button("Play", {10, 10});
    const EntityId quit = button("Quit", {10, 60});
    updateUi(s, {800, 600});

    UiFrame f = updateUiInput(s, at({50, 30}, false, false, false));
    CHECK(f.pointerOverUi);
    CHECK_FALSE(f.usedPointer);
    CHECK(s.get<UiButton>(play)->hovered);
    CHECK(buttonState(*s.get<UiButton>(play)) == 1);
    f = updateUiInput(s, at({50, 30}, true, true, false));
    CHECK(f.usedPointer);
    CHECK(f.events.empty());
    CHECK(buttonState(*s.get<UiButton>(play)) == 2);
    f = updateUiInput(s, at({50, 30}, false, false, true));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].element == play);
    CHECK_FALSE(s.get<UiButton>(play)->focused); // the mouse doesn't give keyboard focus (D-108)
    CHECK(buttonState(*s.get<UiButton>(play)) == 1);

    // Pressed on one, let go over another (or nowhere): no click.
    updateUiInput(s, at({50, 30}, true, true, false));
    f = updateUiInput(s, at({50, 80}, false, false, true));
    CHECK(f.events.empty());
    updateUiInput(s, at({50, 80}, true, true, false));
    f = updateUiInput(s, at({600, 500}, false, false, true));
    CHECK(f.events.empty());
    CHECK_FALSE(f.pointerOverUi);

    // A press on empty space: the game's.
    f = updateUiInput(s, at({600, 500}, true, true, false));
    CHECK_FALSE(f.usedPointer);

    // Disabled: shown so, and can't be pressed; a plain image on top takes the pointer away from a button.
    s.get<UiButton>(play)->enabled = false;
    CHECK(buttonState(*s.get<UiButton>(play)) == 4);
    updateUiInput(s, at({50, 30}, true, true, false));
    f = updateUiInput(s, at({50, 30}, false, false, true));
    CHECK(f.events.empty());
    s.get<UiButton>(play)->enabled = true;
    const EntityId cover = s.create("Cover", canvas);
    s.set(cover, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {800, 50}));
    s.set<UiImage>(cover);
    updateUi(s, {800, 600});
    updateUiInput(s, at({50, 30}, true, true, false));
    f = updateUiInput(s, at({50, 30}, false, false, true));
    CHECK(f.events.empty());
    CHECK(f.pointerOverUi);
    s.info(cover).active = false;
    updateUiInput(s, at({50, 30}, true, true, false));
    CHECK(updateUiInput(s, at({50, 30}, false, false, true)).events.size() == 1);

    // The tint follows the state.
    render::RenderWorld world;
    UiButton& b = *s.get<UiButton>(quit);
    b.hoverColor = {1, 0, 0, 1};
    updateUiInput(s, at({50, 80}, false, false, false));
    updateUi(s, {800, 600}, &world);
    bool red = false;
    for (const render::UiQuad& q : world.ui) red |= q.rect.y == 60 && q.color.x == 1 && q.color.y == 0;
    CHECK(red);
}

#include <ayana/platform/InputState.h>
#include <ayana/scene/ScriptList.h>

namespace {
UiInput keys(bool up, bool down, bool left, bool right, bool next = false, bool submit = false) {
    UiInput in;
    in.up = up;
    in.downKey = down;
    in.left = left;
    in.right = right;
    in.next = next;
    in.submit = submit;
    return in;
}
EntityId focusedButton(const Scene& s) {
    for (const EntityId e : s.all())
        if (const UiButton* b = s.get<UiButton>(e); b && b->focused) return e;
    return kNoEntity;
}
} // namespace

TEST_CASE("ui: keyboard and gamepad navigation and submit") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    // A 2 x 2 grid of buttons: A B / C D, and an image (not focusable).
    std::vector<EntityId> b;
    for (int i = 0; i < 4; ++i) {
        const EntityId e = s.create(std::string(1, static_cast<char>('A' + i)), canvas);
        s.set(e, rect({0, 0}, {0, 0}, {0, 0}, {float(100 + (i % 2) * 200), float(100 + (i / 2) * 100)}, {150, 60}));
        s.set<UiImage>(e);
        s.set<UiButton>(e);
        b.push_back(e);
    }
    updateUi(s, {800, 600});
    // Nothing focused: a direction alone does nothing unless it's Tab... any navigation key focuses the first.
    UiFrame f = updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == kNoEntity);
    CHECK_FALSE(f.usedKeys);
    f = updateUiInput(s, keys(false, false, false, false, true));
    CHECK(focusedButton(s) == b[0]);
    CHECK(f.usedKeys);
    CHECK(buttonState(*s.get<UiButton>(b[0])) == 3);
    updateUiInput(s, keys(false, false, false, true));
    CHECK(focusedButton(s) == b[1]);
    updateUiInput(s, keys(false, true, false, false));
    CHECK(focusedButton(s) == b[3]);
    updateUiInput(s, keys(false, false, true, false));
    CHECK(focusedButton(s) == b[2]);
    updateUiInput(s, keys(false, false, true, false)); // nothing further left: stays
    CHECK(focusedButton(s) == b[2]);
    updateUiInput(s, keys(false, false, false, false, true)); // Tab: the next in order, around
    CHECK(focusedButton(s) == b[3]);
    updateUiInput(s, keys(false, false, false, false, true));
    CHECK(focusedButton(s) == b[0]);
    // An explicit neighbour wins.
    UiNavigation nav;
    nav.down = b[3];
    s.set(b[0], nav);
    updateUiInput(s, keys(false, true, false, false));
    CHECK(focusedButton(s) == b[3]);
    // Submit clicks the focused one.
    f = updateUiInput(s, keys(false, false, false, false, false, true));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].element == b[3]);
    // The mouse ends keyboard focus.
    updateUiInput(s, at({700, 500}, true, true, false));
    CHECK(focusedButton(s) == kNoEntity);
    f = updateUiInput(s, keys(false, false, false, false, false, true));
    CHECK(f.events.empty());
    CHECK_FALSE(f.usedKeys); // Space reaches the game again
    // A hidden or disabled focus goes away; skipped elements are never focused.
    updateUiInput(s, keys(false, false, false, false, true));
    s.get<UiButton>(b[0])->enabled = false;
    updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == kNoEntity);
    s.get<UiButton>(b[0])->enabled = true;
    UiNavigation skip;
    skip.skip = true;
    s.set(b[0], skip);
    updateUiInput(s, keys(false, false, false, false, true));
    CHECK(focusedButton(s) == b[1]);
}

TEST_CASE("ui: a canvas's first selected element is focused when it shows; keys are taken from the game") {
    registerReflection();
    Scene s;
    const EntityId hud = s.create("HUD");
    s.set<UiCanvas>(hud);
    const EntityId hudButton = s.create("Map", hud);
    s.set<UiRect>(hudButton);
    s.set<UiButton>(hudButton);
    const EntityId menu = s.create("Menu");
    UiCanvas mc;
    mc.order = 10;
    s.set(menu, mc);
    const EntityId resume = s.create("Resume", menu);
    s.set<UiRect>(resume);
    s.set<UiButton>(resume);
    s.get<UiCanvas>(menu)->firstSelected = resume;
    s.info(menu).active = false;
    updateUi(s, {800, 600});
    updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == kNoEntity); // the HUD has no first selected: the arrows stay the game's
    s.info(menu).active = true;
    updateUi(s, {800, 600});
    const UiFrame f = updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == resume);
    CHECK(f.usedKeys);
    // Closed and opened again (a pause menu's second time): focused again.
    s.info(menu).active = false;
    updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == kNoEntity);
    s.info(menu).active = true;
    updateUiInput(s, UiInput{});
    CHECK(focusedButton(s) == resume);

    platform::InputState input;
    platform::Event e;
    e.type = platform::EventType::KeyDown;
    for (const platform::Key k : {platform::Key::Space, platform::Key::A, platform::Key::Down}) {
        e.key = k;
        input.handle(e);
    }
    UiPadMemory pad;
    UiInput in;
    readUiKeys(input, pad, in);
    CHECK(in.submit);
    CHECK(in.downKey);
    consumeUiKeys(input);
    CHECK_FALSE(input.keyDown(platform::Key::Space));
    CHECK_FALSE(input.keyPressed(platform::Key::Down));
    CHECK(input.keyDown(platform::Key::A)); // not a navigation key
}

TEST_CASE("ui: a click calls the On Click method on the target's Lua scripts") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId menu = s.create("Menu"); // the scripts live here
    addScript(s, menu, ScriptLanguage::Lua, "menu.lua");
    addScript(s, menu, ScriptLanguage::Lua, "other.lua");
    const EntityId play = s.create("Play", canvas);
    s.set(play, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {100, 40}));
    UiButton pb;
    pb.onClick = {menu, "start_game"};
    s.set(play, pb);
    const EntityId self = s.create("Self", canvas); // no target: its own scripts
    s.set(self, rect({0, 0}, {0, 0}, {0, 0}, {0, 100}, {100, 40}));
    UiButton sb;
    sb.onClick.method = "pressed";
    s.set(self, sb);
    addScript(s, self, ScriptLanguage::Lua, "self.lua");
    const EntityId missing = s.create("Missing", canvas);
    s.set(missing, rect({0, 0}, {0, 0}, {0, 0}, {0, 200}, {100, 40}));
    UiButton mb;
    mb.onClick.method = "nobody_has_this";
    s.set(missing, mb);

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string& path) -> std::optional<std::string> {
        if (path == "menu.lua") return "clicks = 0 function start_game(self, sender) clicks = clicks + 1 game.state.from = sender.name end";
        if (path == "other.lua") return "function start_game(self) game.state.other = true end";
        return "function pressed(self, sender) game.state.self = sender.name end";
    });
    lua.startScripts();
    updateUi(s, {800, 600});
    for (const vec2 p : {vec2{50, 20}, vec2{50, 120}, vec2{50, 220}}) {
        updateUiInput(s, at(p, true, true, false));
        lua.queueUiEvents(updateUiInput(s, at(p, false, false, true)).events);
        lua.update(1.0f / 60.0f);
        lua.update(1.0f / 60.0f);
    }
    CHECK(lua.execute("game.state.from").text == "Play");
    CHECK(lua.execute("game.state.other").text == "true"); // every script on the target that has it
    CHECK(lua.execute("game.state.self").text == "Self");
    CHECK(lua.scriptVariableJson(menu, "clicks").text == "1");
}

namespace {
UiImage plain(UiImageMode mode = UiImageMode::Simple) {
    UiImage i;
    i.mode = mode;
    return i;
}
} // namespace

TEST_CASE("ui: a progress bar's fill shows the value: shortened, or cut when Filled") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId bar = s.create("Bar", canvas);
    s.set(bar, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {400, 20}));
    s.set(bar, plain());
    const EntityId fill = s.create("Fill", bar);
    s.set(fill, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    s.set(fill, plain());
    UiProgressBar pb;
    pb.value = 25.0f;
    pb.min = 0.0f;
    pb.max = 100.0f;
    pb.fill = fill;
    s.set(bar, pb);

    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(fill)->rect, {100, 100, 100, 20}));
    s.get<UiProgressBar>(bar)->direction = UiFillDirection::RightToLeft;
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(fill)->rect, {400, 100, 100, 20}));
    s.get<UiProgressBar>(bar)->value = 150.0f; // clamped
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(fill)->rect, {100, 100, 400, 20}));

    // A Filled image keeps its rectangle and is cut when drawn.
    s.get<UiProgressBar>(bar)->value = 50.0f;
    s.get<UiProgressBar>(bar)->direction = UiFillDirection::LeftToRight;
    s.get<UiImage>(fill)->mode = UiImageMode::Filled;
    s.get<UiImage>(fill)->fill = 1.0f;
    render::RenderWorld world;
    updateUi(s, {800, 600}, &world);
    CHECK(near(s.get<UiRect>(fill)->rect, {100, 100, 400, 20}));
    REQUIRE(world.ui.size() == 2);
    CHECK(near(world.ui[1].rect, {100, 100, 200, 20}));
    CHECK(s.get<UiImage>(fill)->fill == 1.0f); // the scene isn't changed
}

TEST_CASE("ui: toggles flip on click, hide their checkmark when off, and radio groups keep one on") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const auto makeToggle = [&](const char* name, float y, bool on, EntityId group) {
        const EntityId t = s.create(name, canvas);
        s.set(t, rect({0, 0}, {0, 0}, {0, 0}, {0, y}, {100, 40}));
        s.set(t, plain());
        s.set<UiButton>(t);
        const EntityId check = s.create("Check", t);
        s.set(check, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {-10, -10}));
        s.set(check, plain());
        const EntityId dot = s.create("Dot", check); // hidden with it
        s.set(dot, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {-10, -10}));
        s.set(dot, plain());
        UiToggle tg;
        tg.isOn = on;
        tg.checkmark = check;
        tg.group = group;
        s.set(t, tg);
        return std::pair{t, dot};
    };
    const auto [box, dot] = makeToggle("Box", 0, true, EntityId{});
    const auto click = [&](vec2 p) {
        updateUiInput(s, at(p, true, true, false));
        return updateUiInput(s, at(p, false, false, true));
    };

    updateUi(s, {800, 600});
    CHECK(std::ranges::count(uiDrawOrder(s), dot) == 1);
    UiFrame f = click({50, 20});
    CHECK_FALSE(s.get<UiToggle>(box)->isOn);
    REQUIRE(f.events.size() == 2);
    CHECK(f.events[0].kind == UiEvent::Kind::Click);
    CHECK(f.events[1].kind == UiEvent::Kind::ValueChanged);
    CHECK(f.events[1].element == box);
    CHECK(hiddenByToggle(s, dot));
    CHECK(std::ranges::count(uiDrawOrder(s), dot) == 0);
    render::RenderWorld world;
    updateUi(s, {800, 600}, &world);
    CHECK(world.ui.size() == 1); // the box only
    click({50, 20});
    CHECK(s.get<UiToggle>(box)->isOn);

    // Radio buttons.
    const EntityId group = s.create("Difficulty", canvas);
    const auto [easy, easyDot] = makeToggle("Easy", 100, true, group);
    const auto [hard, hardDot] = makeToggle("Hard", 150, false, group);
    updateUi(s, {800, 600});
    f = click({50, 170});
    CHECK(s.get<UiToggle>(hard)->isOn);
    CHECK_FALSE(s.get<UiToggle>(easy)->isOn);
    CHECK(f.events.size() == 3); // Click, then both changed
    f = click({50, 170}); // already on: stays on
    CHECK(s.get<UiToggle>(hard)->isOn);
    CHECK(f.events.size() == 1);
    // Enter on a focused toggle flips it too.
    UiInput tab = keys(false, false, false, false, true);
    updateUiInput(s, tab);
    const EntityId focused = focusedButton(s);
    const bool was = s.get<UiToggle>(focused)->isOn;
    updateUiInput(s, keys(false, false, false, false, false, true));
    CHECK(s.get<UiToggle>(focused)->isOn != was);
    (void)easyDot;
    (void)hardDot;
}

TEST_CASE("ui: sliders follow the pointer, step with the arrows, round, and move their handle") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId slider = s.create("Volume", canvas);
    s.set(slider, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {400, 20}));
    s.set(slider, plain());
    s.set<UiButton>(slider);
    const EntityId fill = s.create("Fill", slider);
    s.set(fill, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    s.set(fill, plain());
    const EntityId handle = s.create("Handle", slider);
    s.set(handle, rect({0, .5f}, {0, .5f}, {0, .5f}, {0, 0}, {20, 30}));
    s.set(handle, plain());
    UiSlider sl;
    sl.value = 0.0f;
    sl.fill = fill;
    sl.handle = handle;
    s.set(slider, sl);
    const EntityId below = s.create("Below", canvas);
    s.set(below, rect({0, 0}, {0, 0}, {0, 0}, {100, 200}, {400, 40}));
    s.set<UiButton>(below);

    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(handle)->rect, {90, 95, 20, 30}));
    // Press at a quarter (on the handle's side of the track), drag to three quarters, then past the end.
    UiFrame f = updateUiInput(s, at({200, 110}, true, true, false));
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(0.25f));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].kind == UiEvent::Kind::ValueChanged);
    updateUiInput(s, at({400, 150}, true, false, false)); // off the track: it still follows
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(0.75f));
    f = updateUiInput(s, at({400, 150}, true, false, false));
    CHECK(f.events.empty()); // no change, no event
    updateUiInput(s, at({900, 110}, true, false, false));
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(1.0f));
    updateUiInput(s, at({900, 110}, false, false, true));
    updateUiInput(s, at({200, 110}, false, false, false)); // released: hovering doesn't move it
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(1.0f));
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(fill)->rect, {100, 100, 400, 20}));
    CHECK(near(s.get<UiRect>(handle)->rect, {490, 95, 20, 30}));

    // Focused: Left and Right step it (a tenth), Down still moves the focus.
    updateUiInput(s, keys(false, false, false, false, true)); // Tab: the slider
    REQUIRE(focusedButton(s) == slider);
    f = updateUiInput(s, keys(false, false, true, false));
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(0.9f));
    CHECK(f.events.size() == 1);
    CHECK(focusedButton(s) == slider);
    updateUiInput(s, keys(false, false, false, true));
    updateUiInput(s, keys(false, false, false, true)); // at the end already
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(1.0f));
    updateUiInput(s, keys(false, true, false, false));
    CHECK(focusedButton(s) == below);

    // Whole numbers.
    UiSlider& w = *s.get<UiSlider>(slider);
    w.min = 0.0f;
    w.max = 10.0f;
    w.wholeNumbers = true;
    updateUiInput(s, at({100 + 400 * 0.33f, 110}, true, true, false));
    CHECK(s.get<UiSlider>(slider)->value == 3.0f);
    updateUiInput(s, at({100, 110}, false, false, true));
    CHECK(sliderClamp(w, 7.6f) == 8.0f);
    CHECK(sliderClamp(w, -2.0f) == 0.0f);

    // Vertical, bottom to top: the bottom is Min; Up steps it up.
    w.direction = UiFillDirection::BottomToTop;
    CHECK(sliderValueAt(w, {0, 0, 20, 400}, {10, 400}) == 0.0f);
    CHECK(sliderValueAt(w, {0, 0, 20, 400}, {10, 100}) == 8.0f);
    w.value = 5.0f;
    updateUiInput(s, keys(false, false, false, false, true));
    REQUIRE(focusedButton(s) == slider);
    updateUiInput(s, keys(true, false, false, false));
    CHECK(s.get<UiSlider>(slider)->value == 6.0f);
}

TEST_CASE("ui: On Value Changed calls the target's scripts, which read the new value") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId slider = s.create("Volume", canvas);
    s.set(slider, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {100, 20}));
    s.set<UiButton>(slider);
    UiSlider sl;
    sl.value = 0.0f;
    sl.onValueChanged.method = "volume_changed";
    s.set(slider, sl);
    const EntityId toggle = s.create("Music", canvas);
    s.set(toggle, rect({0, 0}, {0, 0}, {0, 0}, {0, 100}, {100, 40}));
    s.set<UiButton>(toggle);
    UiToggle tg;
    tg.onValueChanged = {slider, "music_changed"};
    s.set(toggle, tg);
    addScript(s, slider, ScriptLanguage::Lua, "settings.lua");

    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) -> std::optional<std::string> {
        return "function volume_changed(self, sender) game.state.volume = sender.UiSlider.value end\n"
               "function music_changed(self, sender) game.state.music = sender.UiToggle.isOn end";
    });
    lua.startScripts();
    updateUi(s, {800, 600});
    lua.queueUiEvents(updateUiInput(s, at({50, 10}, true, true, false)).events);
    lua.queueUiEvents(updateUiInput(s, at({50, 10}, false, false, true)).events);
    updateUiInput(s, at({50, 120}, true, true, false));
    lua.queueUiEvents(updateUiInput(s, at({50, 120}, false, false, true)).events);
    lua.update(1.0f / 60.0f);
    lua.update(1.0f / 60.0f);
    CHECK(lua.execute("game.state.volume").text == "0.5");
    CHECK(lua.execute("game.state.music").text == "false");
}

namespace {
// A 200 x 100 scroll view at (100, 100) holding a column of ten 40-high buttons (content 400 + 9 * 0 spacing).
struct ScrollScene {
    Scene s;
    EntityId view, content;
    std::vector<EntityId> items;
    ScrollScene() {
        const EntityId canvas = s.create("Canvas");
        UiCanvas c;
        c.scaleMode = UiScaleMode::ConstantPixels;
        s.set(canvas, c);
        view = s.create("View", canvas);
        s.set(view, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {200, 100}));
        s.set(view, plain());
        content = s.create("Content", view);
        s.set(content, rect({0, 0}, {1, 0}, {.5f, 0}, {0, 0}, {0, 0}));
        UiLayout l;
        l.mode = UiLayoutMode::Column;
        l.spacing = 0.0f;
        l.align = UiAlign::Stretch;
        l.fitContent = true;
        s.set(content, l);
        for (int i = 0; i < 10; ++i) {
            const EntityId item = s.create("Item " + std::to_string(i), content);
            s.set(item, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 40}));
            s.set(item, plain());
            s.set<UiButton>(item);
            items.push_back(item);
        }
        UiScrollView sv;
        sv.content = content;
        s.set(view, sv);
    }
    UiScrollView& sv() { return *s.get<UiScrollView>(view); }
};
} // namespace

TEST_CASE("ui: a scroll view moves its content, keeps it in range, and clips what's under it") {
    ScrollScene t;
    updateUi(t.s, {800, 600});
    CHECK(t.sv().maxScroll == vec2{0, 300});
    CHECK(near(t.s.get<UiRect>(t.items[0])->rect, {100, 100, 200, 40}));
    t.sv().scroll = {50, 120}; // not horizontal: x does nothing
    updateUi(t.s, {800, 600});
    CHECK(near(t.s.get<UiRect>(t.items[3])->rect, {100, 100, 200, 40}));
    t.sv().scroll.y = 1000; // past the end: shown at the end, the field left as set
    render::RenderWorld world;
    updateUi(t.s, {800, 600}, &world);
    CHECK(near(t.s.get<UiRect>(t.items[9])->rect, {100, 160, 200, 40}));
    CHECK(t.sv().scroll.y == 1000.0f);
    // Only what's in view is drawn (the view, items 7, 8 and 9 and part of 6), clipped to the view.
    REQUIRE(world.ui.size() == 4);
    CHECK(world.ui[0].clip.z < 0.0f);
    for (usize i = 1; i < world.ui.size(); ++i) CHECK(near(world.ui[i].clip, {100, 100, 200, 100}));
    CHECK(near(uiClip(t.s, t.items[0]), {100, 100, 200, 100}));
    CHECK(uiClip(t.s, t.view).z < 0.0f);
}

TEST_CASE("ui: scroll views take the wheel, drags (which don't click), the right stick, and follow the focus") {
    ScrollScene t;
    updateUi(t.s, {800, 600});
    // Out of view items aren't hit: below the view, item 3 would be at y 220.
    UiFrame f = updateUiInput(t.s, at({150, 230}, false, false, false));
    CHECK_FALSE(t.s.get<UiButton>(t.items[3])->hovered);
    CHECK_FALSE(f.pointerOverUi);

    // The wheel: 60 per notch, down is positive scroll.
    UiInput wheel = at({150, 150}, false, false, false);
    wheel.wheel = -2.0f;
    f = updateUiInput(t.s, wheel);
    CHECK(f.usedWheel);
    CHECK(t.sv().scroll.y == 120.0f);
    wheel.wheel = 10.0f;
    updateUiInput(t.s, wheel);
    CHECK(t.sv().scroll.y == 0.0f);
    wheel.pointer = {500, 500}; // not over it
    wheel.wheel = -1.0f;
    CHECK_FALSE(updateUiInput(t.s, wheel).usedWheel);

    // A drag scrolls and the button pressed doesn't click; a short move still clicks.
    updateUiInput(t.s, at({150, 195}, true, true, false));
    updateUiInput(t.s, at({150, 190}, true, false, false));
    f = updateUiInput(t.s, at({150, 190}, false, false, true));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].element == t.items[2]);
    CHECK(t.sv().scroll.y == 0.0f);
    updateUiInput(t.s, at({150, 180}, true, true, false));
    updateUiInput(t.s, at({150, 160}, true, false, false));
    f = updateUiInput(t.s, at({150, 100}, true, false, false));
    CHECK(f.usedPointer);
    CHECK(t.sv().scroll.y == 80.0f);
    f = updateUiInput(t.s, at({150, 100}, false, false, true));
    CHECK(f.events.empty());
    CHECK_FALSE(t.sv().dragging);

    // The right stick.
    t.sv().scroll.y = 0.0f;
    UiInput stick;
    stick.pointerInside = true;
    stick.pointer = {150, 150};
    stick.stick = {0.0f, 1.0f};
    updateUiInput(t.s, stick);
    CHECK(t.sv().scroll.y == 15.0f);

    // Following the focus: Tab to item 0, then Down to item 4 one at a time; the view scrolls to keep each in view.
    t.sv().scroll.y = 0.0f;
    updateUi(t.s, {800, 600});
    updateUiInput(t.s, keys(false, false, false, false, true));
    REQUIRE(focusedButton(t.s) == t.items[0]);
    for (int i = 1; i <= 4; ++i) {
        updateUiInput(t.s, keys(false, true, false, false));
        updateUi(t.s, {800, 600});
    }
    REQUIRE(focusedButton(t.s) == t.items[4]);
    // Item 4 spans 160..200 in the content; the view shows 100 less 8 at each side.
    CHECK(t.sv().scroll.y == doctest::Approx(108.0f));
    const vec4 r = t.s.get<UiRect>(t.items[4])->rect;
    CHECK(r.y + r.w <= 200.0f - 8.0f + 0.01f);
}

namespace {
UiInput typing(const std::string& text) {
    UiInput in;
    in.edit.typed = text;
    return in;
}
UiInput editKeys(void (*set)(UiInput::Edit&)) {
    UiInput in;
    set(in.edit);
    return in;
}
} // namespace

TEST_CASE("ui: text inputs: start editing, type, move, select, delete, clipboard, limits and submit") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Name", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {300, 40}));
    s.set(field, plain());
    s.set<UiButton>(field);
    s.set(field, UiTextInput{});
    const EntityId other = s.create("Other", canvas);
    s.set(other, rect({0, 0}, {0, 0}, {0, 0}, {0, 100}, {300, 40}));
    s.set<UiButton>(other);
    UiTextInput& ti = *s.get<UiTextInput>(field);
    updateUi(s, {800, 600});

    // Not editing: typing does nothing and the game keeps its keys.
    UiFrame f = updateUiInput(s, typing("x"));
    CHECK(ti.text.empty());
    CHECK_FALSE(f.typing);

    // A click starts editing; typing inserts (control characters dropped), and each change is an event.
    updateUiInput(s, at({50, 20}, true, true, false));
    updateUiInput(s, at({50, 20}, false, false, true));
    CHECK(ti.editing);
    f = updateUiInput(s, typing("Héllo\n"));
    CHECK(f.typing);
    CHECK(f.usedKeys);
    CHECK(ti.text == "Héllo");
    CHECK(ti.caret == 5);
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].kind == UiEvent::Kind::ValueChanged);
    f = updateUiInput(s, editKeys([](UiInput::Edit& e) { e.left = true; }));
    CHECK(f.events.empty()); // moving isn't a change
    updateUiInput(s, typing("!"));
    CHECK(ti.text == "Héll!o");
    // Arrows and Enter don't navigate while typing; Shift+Home selects to the start.
    UiInput down = keys(false, true, false, false);
    updateUiInput(s, down);
    CHECK(ti.editing);
    CHECK(focusedButton(s) == kNoEntity);
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.home = true;
        e.shift = true;
    }));
    CHECK(ti.caret == 0);
    CHECK(ti.anchor == 5); // the caret was after the "!"
    f = updateUiInput(s, editKeys([](UiInput::Edit& e) { e.copy = true; }));
    CHECK(f.copied);
    CHECK(f.clipboard == "Héll!");

    // Select all, cut, paste, word deletion.
    f = updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.selectAll = true;
        e.cut = true;
    }));
    CHECK(f.copied);
    CHECK(f.clipboard == "Héll!o");
    CHECK(ti.text.empty());
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.paste = true;
        e.pasteText = "one two\tthree";
    }));
    CHECK(ti.text == "one twothree"); // the tab is a control character
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.backspace = true;
        e.word = true;
    }));
    CHECK(ti.text == "one ");
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.left = true;
        e.word = true;
    }));
    CHECK(ti.caret == 0);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.del = true; }));
    CHECK(ti.text == "ne ");

    // Max length.
    ti.maxLength = 5;
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.end = true; }));
    updateUiInput(s, typing("abcdef"));
    CHECK(ti.text == "ne ab");

    // Enter submits and stops editing.
    f = updateUiInput(s, editKeys([](UiInput::Edit& e) { e.enter = true; }));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].kind == UiEvent::Kind::Submit);
    CHECK_FALSE(ti.editing);

    // From the keyboard: Tab to it, Enter starts editing at the end, Tab leaves for the next.
    updateUiInput(s, keys(false, false, false, false, true));
    REQUIRE(focusedButton(s) == field);
    f = updateUiInput(s, keys(false, false, false, false, false, true));
    CHECK(ti.editing);
    CHECK(f.typing);
    CHECK(ti.caret == 5);
    UiInput space = keys(false, false, false, false, false, true); // Space is submit for buttons...
    space.edit.typed = " ";
    updateUiInput(s, space);
    CHECK(ti.editing); // ...but types a space here (the limit holds)
    updateUiInput(s, keys(false, false, false, false, true));
    CHECK_FALSE(ti.editing);
    CHECK(focusedButton(s) == other);

    // A click elsewhere ends editing; Escape does too.
    updateUiInput(s, at({50, 20}, true, true, false));
    CHECK(ti.editing);
    updateUiInput(s, at({50, 20}, false, false, true));
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.escape = true; }));
    CHECK_FALSE(ti.editing);
    updateUiInput(s, at({50, 20}, true, true, false));
    updateUiInput(s, at({600, 500}, true, true, false));
    CHECK_FALSE(ti.editing);
}

TEST_CASE("ui: a text input draws its placeholder, text, selection and caret, scrolled; clicks place the caret") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Field", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {200, 40}));
    s.set<UiButton>(field);
    const EntityId text = s.create("Text", field);
    s.set(text, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    UiText t;
    t.text = "ignored";
    t.size = 20;
    t.verticalAlign = render::TextVAlign::Middle;
    s.set(text, t);
    UiTextInput input;
    input.textElement = text;
    input.placeholder = "Name";
    s.set(field, input);
    UiTextInput& ti = *s.get<UiTextInput>(field);

    render::RenderWorld world;
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    CHECK(world.ui.size() == 4); // "Name", in the placeholder color
    for (const render::UiQuad& q : world.ui) CHECK(near(q.clip, {100, 100, 200, 40}));
    CHECK(s.get<UiText>(text)->text == "ignored"); // the scene isn't changed

    // Editing with some text: the glyphs, then the caret at the end.
    ti.text = "abc";
    ti.editing = true;
    ti.caret = ti.anchor = 3;
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    REQUIRE(world.ui.size() == 4);
    const render::UiQuad caret = world.ui.back();
    CHECK(caret.rect.x > world.ui[2].rect.x); // after the c
    CHECK(caret.rect.w >= 1.0f);
    // A selection goes behind the text.
    ti.anchor = 0;
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    REQUIRE(world.ui.size() == 5);
    CHECK(world.ui[0].rect.x == doctest::Approx(100));
    CHECK(world.ui[0].rect.x + world.ui[0].rect.z == doctest::Approx(caret.rect.x).epsilon(0.02));

    // A click near the start of the b puts the caret before it.
    ti.anchor = ti.caret;
    const float bx = world.ui[2].rect.x; // the b glyph's left
    updateUiInput(s, at({bx + 1.0f, 120}, true, true, false));
    updateUiInput(s, at({bx + 1.0f, 120}, false, false, true));
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    CHECK(ti.caret == 1);
    CHECK(ti.anchor == 1);

    // Long text scrolls left to keep the caret (at the end) in view, and passwords show dots.
    ti.text = std::string(60, 'm');
    ti.caret = ti.anchor = 60;
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    CHECK(ti.scroll > 0.0f);
    CHECK(world.ui.back().rect.x <= 300.0f);
    CHECK(world.ui.back().rect.x >= 290.0f);
    ti.password = true;
    ti.text = "secret";
    ti.caret = ti.anchor = 6;
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    REQUIRE(world.ui.size() == 7); // six dots and the caret
    CHECK(world.ui[0].rect.z == doctest::Approx(world.ui[5].rect.z));
}

TEST_CASE("ui: right-to-left text: its font is found, and a text field's caret, arrows, selection and scrolling follow it") {
    Project p;
    std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoSansHebrew-Regular.ttf", p.dir / "Fonts" / "NotoSansHebrew-Regular.ttf");
    REQUIRE(p.db.open(p.dir));
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    render::FontCache::Entry* inter = fonts.defaultFont();
    REQUIRE(inter);
    CHECK(fonts.fontsFor(*inter, "Hello").size() == 1);
    CHECK(fonts.fontsFor(*inter, "Hello \u05E9\u05DC\u05D5\u05DD").size() == 2);
    CHECK(fonts.fontsFor(*inter, "\u0E01").size() == 1); // Thai: no font has it

    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Field", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {200, 40}));
    s.set<UiButton>(field);
    UiText t;
    t.size = 20;
    s.set(field, t);
    UiTextInput input;
    input.text = "\u05D0\u05D1\u05D2"; // alef, bet, gimel
    input.editing = true;
    s.set(field, input);
    UiTextInput& ti = *s.get<UiTextInput>(field);
    render::RenderWorld world;
    const auto draw = [&] {
        world.clear();
        updateUi(s, {800, 600}, &world, nullptr, &fonts);
    };
    draw();
    REQUIRE(world.ui.size() == 4);
    CHECK(world.ui.back().rect.x >= 297.0f); // the caret before the first letter: at the right edge
    CHECK(ti.fromRight);
    // Left goes on through the text, Right goes back.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.left = true; }));
    draw();
    CHECK(ti.caret == 1);
    CHECK(world.ui.back().rect.x < 297.0f);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.right = true; }));
    CHECK(ti.caret == 0);
    // A selection of the first two letters lies at the right.
    ti.caret = 2;
    ti.anchor = 0;
    draw();
    REQUIRE(world.ui.size() == 5);
    CHECK(world.ui[0].rect.x + world.ui[0].rect.z == doctest::Approx(300));
    CHECK(world.ui[0].rect.x == doctest::Approx(world.ui.back().rect.x).epsilon(0.01));
    // A click at the left of it all goes after the last letter.
    updateUiInput(s, at({102, 120}, true, true, false));
    updateUiInput(s, at({102, 120}, false, false, true));
    draw();
    CHECK(ti.caret == 3);
    // Longer than the field: scrolled so that the caret at the end, on the left, is seen.
    ti.text.clear();
    for (int i = 0; i < 60; ++i) ti.text += "\u05D0";
    ti.caret = ti.anchor = 60;
    draw();
    CHECK(ti.scroll > 0.0f);
    CHECK(world.ui.back().rect.x >= 100.0f);
    CHECK(world.ui.back().rect.x <= 110.0f);
    // An accent goes with its letter.
    ti.text = "e\u0301x";
    ti.caret = ti.anchor = 0;
    draw();
    CHECK_FALSE(ti.fromRight);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.right = true; }));
    CHECK(ti.caret == 2);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.left = true; }));
    CHECK(ti.caret == 0);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.del = true; }));
    CHECK(ti.text == "x");

    // With several lines, the same.
    ti.multiline = true;
    ti.text = "\u05D0\u05D1\n\u05D2\u05D3";
    ti.caret = ti.anchor = 3;
    draw();
    CHECK(ti.fromRight);
    CHECK(world.ui.back().rect.x >= 297.0f);
    ti.anchor = 0;
    draw();
    CHECK(world.ui[0].rect.x + world.ui[0].rect.z == doctest::Approx(300));
}

TEST_CASE("ui: emoji keep their colors, with a shadow of their shape; the arrows and Backspace take a whole one") {
    Project p;
    std::filesystem::copy_file(std::string(AYANA_SOURCE_DIR) + "/tests/fonts/NotoColorEmoji-Few.ttf", p.dir / "Fonts" / "Emoji.ttf"); // before Inter by name
    REQUIRE(p.db.open(p.dir));
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    std::filesystem::rename(p.dir / "Fonts" / "Inter-Regular.ttf", p.dir / "Fonts" / "Text.ttf");
    REQUIRE(p.db.open(p.dir));
    REQUIRE(fonts.defaultFont());
    CHECK(fonts.defaultFont()->font->family() == "Inter"); // not the emoji
    CHECK(fonts.fontsFor(*fonts.defaultFont(), "123").size() == 1);
    CHECK(fonts.fontsFor(*fonts.defaultFont(), "1\uFE0F\u20E3").size() == 2);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId label = s.create("Label", canvas);
    s.set(label, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {200, 40}));
    UiText t;
    t.size = 20;
    t.text = "a\U0001F34E";
    t.color = {1, 0, 0, 0.5f};
    t.shadowColor = {0, 0, 1, 1};
    s.set(label, t);
    render::RenderWorld world;
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    REQUIRE(world.ui.size() == 4); // two shadows, then the letter and the apple
    CHECK(world.ui[1].color.z == doctest::Approx(1));
    CHECK(world.ui[1].color.x == doctest::Approx(0));
    CHECK(world.ui[2].color.y == doctest::Approx(0));
    CHECK(near(world.ui[3].color, {1, 1, 1, 0.5f})); // not tinted, but as see-through as the text

    UiTextInput input;
    input.text = "x\U0001F469\u200D\U0001F680";
    input.editing = true;
    input.caret = input.anchor = 1;
    s.set<UiButton>(label);
    s.set(label, input);
    UiTextInput& ti = *s.get<UiTextInput>(label);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.right = true; }));
    CHECK(ti.caret == 4);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.backspace = true; }));
    CHECK(ti.text == "x");
}

TEST_CASE("ui: a text field's caret keeps to what's typed when the player asked for larger text") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Field", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {400, 60}));
    UiText t;
    t.size = 20;
    s.set(field, t);
    UiTextInput input;
    input.text = "abcdefgh";
    input.editing = true;
    input.caret = input.anchor = 8;
    s.set(field, input);
    render::RenderWorld world;
    accessibility().textScale = 1.5f;
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    accessibility().textScale = 1.0f;
    REQUIRE(world.ui.size() == 9);
    const math::vec4 last = world.ui[7].rect;
    CHECK(last.x + last.z > 100.0f + 8 * 13.0f); // larger
    CHECK(world.ui.back().rect.x == doctest::Approx(last.x + last.z).epsilon(0.03));
}

TEST_CASE("ui: On Submit and On Value Changed reach a text input's scripts") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Name", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {300, 40}));
    s.set<UiButton>(field);
    UiTextInput ti;
    ti.onValueChanged.method = "changed";
    ti.onSubmit.method = "submitted";
    s.set(field, ti);
    addScript(s, field, ScriptLanguage::Lua, "name.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) -> std::optional<std::string> {
        return "changes = 0\nfunction changed(self, sender) changes = changes + 1 end\n"
               "function submitted(self, sender) game.state.name = sender.UiTextInput.text end";
    });
    lua.startScripts();
    updateUi(s, {800, 600});
    updateUiInput(s, at({50, 20}, true, true, false));
    updateUiInput(s, at({50, 20}, false, false, true));
    lua.queueUiEvents(updateUiInput(s, typing("Ada")).events);
    lua.queueUiEvents(updateUiInput(s, typing("!")).events);
    lua.queueUiEvents(updateUiInput(s, editKeys([](UiInput::Edit& e) { e.enter = true; })).events);
    lua.update(1.0f / 60.0f);
    lua.update(1.0f / 60.0f);
    CHECK(lua.execute("game.state.name").text == "Ada!");
    CHECK(lua.scriptVariableJson(field, "changes").text == "2");
}

TEST_CASE("input: typed text, key repeat, and taking every key while a field is edited") {
    platform::InputState input;
    input.beginFrame();
    platform::Event down;
    down.type = platform::EventType::KeyDown;
    down.key = platform::Key::Backspace;
    input.handle(down);
    platform::Event text;
    text.type = platform::EventType::TextInput;
    text.text = "é";
    input.handle(text);
    text.text = "a";
    input.handle(text);
    CHECK(input.text() == "éa");
    CHECK(input.keyPressed(platform::Key::Backspace));
    CHECK(input.keyTyped(platform::Key::Backspace));
    input.beginFrame();
    CHECK(input.text().empty());
    down.repeat = true; // held: repeats are typed, not pressed
    input.handle(down);
    CHECK_FALSE(input.keyPressed(platform::Key::Backspace));
    CHECK(input.keyTyped(platform::Key::Backspace));

    UiInput ui;
    UiPadMemory pad;
    input.handle(text);
    readUiKeys(input, pad, ui);
    CHECK(ui.edit.typed == "a");
    CHECK(ui.edit.backspace);
    consumeUiKeys(input, true);
    CHECK(input.text().empty());
    CHECK_FALSE(input.keyDown(platform::Key::Backspace));
}

TEST_CASE("ui: a layout sizes a child that fits its content by that content, all the way down") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId panel = s.create("Panel", canvas);
    s.set(panel, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {10, 10}));
    UiLayout column;
    column.mode = UiLayoutMode::Column;
    column.spacing = 3;
    column.padding = {5, 5, 5, 5};
    column.align = UiAlign::Start;
    column.fitContent = true;
    s.set(panel, column);
    const EntityId row = s.create("Row", panel);
    s.set(row, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {10, 10})); // its size is a placeholder
    UiLayout r;
    r.mode = UiLayoutMode::Row;
    r.spacing = 2;
    r.fitContent = true;
    s.set(row, r);
    for (int i = 0; i < 3; ++i) {
        const EntityId item = s.create("Item " + std::to_string(i), row);
        s.set(item, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {13, 11}));
    }
    const EntityId below = s.create("Below", panel);
    s.set(below, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {20, 16}));
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(row)->rect, {5, 5, 43, 11}));
    CHECK(near(s.get<UiRect>(below)->rect, {5, 19, 20, 16}));
    CHECK(near(s.get<UiRect>(panel)->rect, {0, 0, 53, 40}));
}

TEST_CASE("ui: text: letter spacing, auto-fit, ellipsis, clipping, outline and the shadow switch") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId label = s.create("Label", canvas);
    s.set(label, rect({0, 0}, {0, 0}, {0, 0}, {10, 10}, {400, 40}));
    UiText t;
    t.text = "Hello";
    t.size = 20;
    s.set(label, t);
    const auto draw = [&] {
        render::RenderWorld world;
        updateUi(s, {800, 600}, &world, nullptr, &fonts);
        return world.ui;
    };
    const auto right = [](const std::vector<render::UiQuad>& q) { return q.back().rect.x + q.back().rect.z; };
    const float plain = right(draw());
    s.get<UiText>(label)->letterSpacing = 4;
    CHECK(right(draw()) == doctest::Approx(plain + 16).epsilon(0.02)); // four gaps before the o
    s.get<UiText>(label)->letterSpacing = 0;

    // Ellipsis: one line too long for 400 units ends in "…" and fits.
    UiText& tt = *s.get<UiText>(label);
    tt.text = "The quick brown fox jumps over the lazy dog, again and again and again";
    tt.wrap = false;
    CHECK(right(draw()) > 410); // visible: past the edge
    tt.overflow = UiTextOverflow::Ellipsis;
    std::vector<render::UiQuad> q = draw();
    CHECK(right(q) <= 410.5f);
    CHECK(q.size() < 60);
    for (const render::UiQuad& g : q) CHECK(near(g.clip, {10, 10, 400, 40}));
    tt.overflow = UiTextOverflow::Visible;
    const std::vector<render::UiQuad> whole = draw();
    const auto inside = std::count_if(whole.begin(), whole.end(), [](const render::UiQuad& g) { return g.rect.x < 410 && g.rect.x + g.rect.z > 10; });
    tt.overflow = UiTextOverflow::Clip;
    q = draw();
    CHECK(static_cast<long>(q.size()) == inside); // not shortened: cut at the edge (glyphs wholly outside aren't drawn)
    for (const render::UiQuad& g : q) CHECK(near(g.clip, {10, 10, 400, 40}));

    // Auto-fit: shrinks until it fits, not below Min Size.
    tt.overflow = UiTextOverflow::Visible;
    tt.autoFit = true;
    tt.size = 40;
    q = draw();
    CHECK(right(q) <= 410.5f);
    const float fitHeight = q.front().rect.w;
    tt.minSize = 39; // doesn't fit at 39 either: stays at 39
    q = draw();
    CHECK(right(q) > 410);
    CHECK(q.front().rect.w > fitHeight);
    tt.autoFit = false;

    // Outline: eight copies around each glyph, then the glyph; the shadow only when switched on.
    tt.text = "Hi";
    tt.size = 20;
    const usize glyphs = draw().size();
    tt.outline = true;
    CHECK(draw().size() == glyphs * 9);
    tt.outline = false;
    tt.shadowColor = {0, 0, 0, 1};
    CHECK(draw().size() == glyphs * 2);
    tt.shadow = false;
    CHECK(draw().size() == glyphs);
}

TEST_CASE("ui: button states: text color, scale over time, sounds, the forced state, and where navigation goes") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const auto makeButton = [&](const char* name, float y) {
        const EntityId b = s.create(name, canvas);
        s.set(b, rect({0, 0}, {0, 0}, {0, 0}, {100, y}, {200, 40}));
        s.set(b, plain());
        UiButton bt;
        bt.hoverText = {1, 0, 0, 1};
        bt.hoverScale = 1.5f;
        bt.scaleTime = 0.1f;
        bt.hoverSound = "Audio/hover.wav";
        bt.focusedSound = "Audio/move.wav";
        s.set(b, bt);
        const EntityId label = s.create("Label", b);
        s.set(label, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
        UiText t;
        t.text = "Go";
        t.color = {1, 1, 1, 1};
        s.set(label, t);
        return b;
    };
    const EntityId a = makeButton("A", 100), b = makeButton("B", 200);
    updateUi(s, {800, 600});

    // Forced (the designer's State preview): the hover look at once, scaled from the centre.
    render::RenderWorld world;
    updateUi(s, {800, 600}, &world, nullptr, &fonts, kNoEntity, 1);
    REQUIRE(world.ui.size() >= 2);
    CHECK(near(world.ui[0].rect, {50, 90, 300, 60})); // 200 x 40 at (100, 100), 1.5x about (200, 120)
    bool red = false;
    for (usize i = 1; i < world.ui.size(); ++i) red |= world.ui[i].color.x > 0.9f && world.ui[i].color.y < 0.1f;
    CHECK(red);
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    CHECK(near(world.ui[0].rect, {100, 100, 200, 40})); // live: normal

    // Hovering: the sound once, the scale moving to 1.5 over 0.1 s.
    UiInput hover = at({150, 120}, false, false, false);
    hover.dt = 0.05f;
    UiFrame f = updateUiInput(s, hover);
    REQUIRE(f.sounds.size() == 1);
    CHECK(f.sounds[0] == "Audio/hover.wav");
    CHECK(s.get<UiButton>(a)->scaleNow == doctest::Approx(1.25f));
    f = updateUiInput(s, hover);
    CHECK(f.sounds.empty());
    CHECK(s.get<UiButton>(a)->scaleNow == doctest::Approx(1.5f));
    world.clear();
    updateUi(s, {800, 600}, &world, nullptr, &fonts);
    CHECK(near(world.ui[0].rect, {50, 90, 300, 60}));
    UiInput away = at({600, 500}, false, false, false);
    away.dt = 0.2f;
    updateUiInput(s, away);
    CHECK(s.get<UiButton>(a)->scaleNow == doctest::Approx(1.0f));

    // Tab focuses A: its focused sound.
    UiInput tab = keys(false, false, false, false, true);
    f = updateUiInput(s, tab);
    REQUIRE(focusedButton(s) == a);
    CHECK(f.sounds == std::vector<std::string>{"Audio/move.wav"});

    // Navigation targets: Down from A is B; nothing below B; an explicit neighbour wins.
    CHECK(uiNavigateFrom(s, a, 1) == b);
    CHECK(uiNavigateFrom(s, b, 1) == kNoEntity);
    CHECK(uiNavigateFrom(s, b, 0) == a);
    UiNavigation nav;
    nav.down = a;
    s.set(b, nav);
    CHECK(uiNavigateFrom(s, b, 1) == a);
    CHECK(uiSelectables(s).size() == 2);
}

TEST_CASE("ui: a column that fits its content and stretches its children keeps its own width") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId panel = s.create("Panel", canvas);
    s.set(panel, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {150, 10}));
    UiLayout l;
    l.mode = UiLayoutMode::Column;
    l.spacing = 6;
    l.padding = {12, 10, 12, 12};
    l.align = UiAlign::Stretch;
    l.fitContent = true;
    s.set(panel, l);
    for (const char* name : {"A", "B"}) {
        const EntityId b = s.create(name, panel);
        s.set(b, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 24})); // width from the column
    }
    updateUi(s, {800, 600});
    CHECK(near(s.get<UiRect>(panel)->rect, {0, 0, 150, 10 + 24 + 6 + 24 + 12}));
    CHECK(near(s.get<UiRect>(s.children(panel)[0])->rect, {12, 10, 126, 24}));
}

TEST_CASE("ui: UI Events: hover, press, release and focus handlers, and every call an event makes") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId menu = s.create("Menu");
    const EntityId play = s.create("Play", canvas);
    s.set(play, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {100, 40}));
    UiButton b;
    b.onClick.method = "clicked";
    s.set(play, b);
    UiEvents ev;
    ev.handlers.push_back({UiEventKind::Hover, {menu, "hovered"}});
    ev.handlers.push_back({UiEventKind::Press, {menu, "pressed"}});
    ev.handlers.push_back({UiEventKind::Release, {{}, "released"}});
    ev.handlers.push_back({UiEventKind::Focus, {menu, "focused"}});
    ev.handlers.push_back({UiEventKind::Click, {menu, "also_clicked"}});
    s.set(play, ev);
    updateUi(s, {800, 600});

    const auto kinds = [](const UiFrame& f) {
        std::vector<UiEvent::Kind> k;
        for (const UiEvent& e : f.events) k.push_back(e.kind);
        return k;
    };
    UiFrame f = updateUiInput(s, at({50, 20}, false, false, false));
    CHECK(kinds(f) == std::vector{UiEvent::Kind::Hover});
    CHECK(updateUiInput(s, at({50, 20}, false, false, false)).events.empty()); // still over it: once
    f = updateUiInput(s, at({50, 20}, true, true, false));
    CHECK(kinds(f) == std::vector{UiEvent::Kind::Press});
    f = updateUiInput(s, at({50, 20}, false, false, true));
    CHECK(kinds(f) == std::vector{UiEvent::Kind::Release, UiEvent::Kind::Click});
    // The click calls the button's On Click, then the handler; the release's handler has no target: the button.
    const std::vector<UiResolvedCall> calls = uiCallsFor(s, {UiEvent::Kind::Click, play});
    REQUIRE(calls.size() == 2);
    CHECK(calls[0].target == play);
    CHECK(calls[0].method == "clicked");
    CHECK(calls[1].target == menu);
    CHECK(calls[1].method == "also_clicked");
    CHECK(uiCallsFor(s, {UiEvent::Kind::Release, play}).front().target == play);
    // Focus by Tab.
    updateUiInput(s, at({600, 500}, false, false, false));
    f = updateUiInput(s, keys(false, false, false, false, true));
    CHECK(kinds(f) == std::vector{UiEvent::Kind::Focus});
    CHECK(std::string(uiEventName(UiEventKind::ValueChanged)) == "On Value Changed");

    // Delivered to Lua like On Click.
    addScript(s, menu, ScriptLanguage::Lua, "menu.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) -> std::optional<std::string> {
        return "log = ''\n"
               "function hovered(self, sender) log = log .. 'h' end\n"
               "function pressed(self, sender) log = log .. 'p' end\n"
               "function also_clicked(self, sender) log = log .. 'c' end\n"
               "function focused(self, sender) log = log .. 'f' end";
    });
    lua.startScripts();
    lua.queueUiEvents({{UiEvent::Kind::Hover, play}, {UiEvent::Kind::Press, play}, {UiEvent::Kind::Click, play},
                       {UiEvent::Kind::Focus, play}});
    lua.update(1.0f / 60.0f);
    lua.update(1.0f / 60.0f);
    CHECK(lua.scriptVariableJson(menu, "log").text == "\"hpcf\"");
}

TEST_CASE("ui: explicit-only navigation goes nowhere without a named neighbour") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId a = s.create("A", canvas), b = s.create("B", canvas), d = s.create("C", canvas);
    s.set(a, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {100, 40}));
    s.set(b, rect({0, 0}, {0, 0}, {0, 0}, {0, 100}, {100, 40}));
    s.set(d, rect({0, 0}, {0, 0}, {0, 0}, {200, 0}, {100, 40}));
    for (const EntityId e : {a, b, d}) s.set<UiButton>(e);
    updateUi(s, {800, 600});
    CHECK(uiNavigateFrom(s, a, 1) == b); // automatic
    UiNavigation nav;
    nav.explicitOnly = true;
    nav.right = d;
    s.set(a, nav);
    CHECK(uiNavigateFrom(s, a, 1) == kNoEntity); // not named: nowhere
    CHECK(uiNavigateFrom(s, a, 3) == d);
    updateUiInput(s, keys(false, false, false, false, true)); // Tab: A
    REQUIRE(focusedButton(s) == a);
    updateUiInput(s, keys(false, true, false, false)); // Down: stays
    CHECK(focusedButton(s) == a);
    updateUiInput(s, keys(false, false, false, true)); // Right: C
    CHECK(focusedButton(s) == d);
}

TEST_CASE("ui: the ui helper for Lua scripts: find, text, show and hide, values, frames") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    s.set<UiCanvas>(canvas);
    const EntityId label = s.create("Score", canvas);
    s.set<UiRect>(label);
    s.set<UiText>(label);
    const EntityId field = s.create("Name", canvas);
    s.set<UiRect>(field);
    s.set<UiTextInput>(field);
    const EntityId bar = s.create("Health", canvas);
    s.set<UiRect>(bar);
    s.set<UiProgressBar>(bar);
    const EntityId toggle = s.create("Music", canvas);
    s.set<UiRect>(toggle);
    s.set<UiToggle>(toggle);
    const EntityId heart = s.create("Heart", canvas);
    s.set<UiRect>(heart);
    s.set<UiImage>(heart);
    const EntityId menu = s.create("Menu", canvas);
    s.set<UiRect>(menu);
    const EntityId game = s.create("Game");
    addScript(s, game, ScriptLanguage::Lua, "game.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) -> std::optional<std::string> {
        return "function on_start(self)\n"
               "  ui.set_text('Score', 'Coins: 3')\n"
               "  ui.set_text('Name', 'Ada')\n"
               "  ui.set_value('Health', 0.25)\n"
               "  ui.set_value('Music', 0)\n"
               "  ui.set_frame('Heart', 1)\n"
               "  ui.hide('Menu')\n"
               "  game.state.read = ui.text('Name') .. ' ' .. ui.value('Health') .. ' ' .. ui.value('Music')\n"
               "  game.state.found = ui.find('Score') ~= nil and ui.find('Nobody') == nil\n"
               "  game.state.missing = ui.set_text('Nobody', 'x')\n"
               "end";
    });
    lua.startScripts();
    lua.update(1.0f / 60.0f);
    CHECK(s.get<UiText>(label)->text == "Coins: 3");
    CHECK(s.get<UiTextInput>(field)->text == "Ada");
    CHECK(s.get<UiProgressBar>(bar)->value == 0.25f);
    CHECK_FALSE(s.get<UiToggle>(toggle)->isOn);
    CHECK(s.get<UiImage>(heart)->frame == 1);
    CHECK_FALSE(s.info(menu).active);
    CHECK(lua.execute("game.state.read").text == "Ada 0.25 0");
    CHECK(lua.execute("game.state.found").text == "true");
    CHECK(lua.execute("game.state.missing").text == "false");
}

TEST_CASE("ui: scrollbars: a handle sized to the view, dragging, jumping, hiding, and no keyboard focus") {
    ScrollScene t;
    // A 10-wide track along the view's right edge, its handle filling it across.
    const EntityId bar = t.s.create("Scrollbar", t.view);
    t.s.set(bar, rect({1, 0}, {1, 1}, {1, .5f}, {0, 0}, {10, 0}));
    t.s.set(bar, plain());
    t.s.set<UiButton>(bar);
    const EntityId handle = t.s.create("Handle", bar);
    t.s.set(handle, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    t.s.set(handle, plain());
    UiScrollbar sb;
    sb.scrollView = t.view;
    sb.handle = handle;
    t.s.set(bar, sb);
    updateUi(t.s, {800, 600});
    updateUi(t.s, {800, 600}); // the second layout knows how far the view scrolls
    // 100 of 400 visible: a quarter of the 100-long track.
    CHECK(near(t.s.get<UiRect>(handle)->rect, {290, 100, 10, 25}));
    t.sv().scroll.y = 150; // half way
    updateUi(t.s, {800, 600});
    CHECK(t.s.get<UiRect>(handle)->rect.y == doctest::Approx(137.5f));

    // Dragging the handle by 15 pixels scrolls by 15 / 75 of the way.
    UiFrame f = updateUiInput(t.s, at({295, 140}, true, true, false));
    CHECK(t.s.get<UiScrollbar>(bar)->dragging);
    CHECK_FALSE(t.sv().dragging); // not a scroll view drag
    updateUiInput(t.s, at({295, 155}, true, false, false));
    CHECK(t.sv().scroll.y == doctest::Approx(150.0f + 15.0f / 75.0f * 300.0f));
    f = updateUiInput(t.s, at({295, 155}, false, false, true));
    CHECK_FALSE(t.s.get<UiScrollbar>(bar)->dragging);
    // Pressing the track above the handle: the handle's centre jumps there.
    updateUi(t.s, {800, 600});
    updateUiInput(t.s, at({295, 112.5f}, true, true, false));
    CHECK(t.sv().scroll.y == doctest::Approx(0.0f));
    updateUiInput(t.s, at({295, 112.5f}, false, false, true));

    // Not a keyboard or gamepad stop.
    for (const EntityId e : uiSelectables(t.s)) CHECK(e != bar);
    // Nothing to scroll: hidden (not drawn, not hit).
    for (usize i = 4; i < t.items.size(); ++i) t.s.info(t.items[i]).active = false; // content 160 > 100: still scrolls
    for (usize i = 2; i < t.items.size(); ++i) t.s.info(t.items[i]).active = false; // content 80 < 100: nothing
    updateUi(t.s, {800, 600});
    updateUi(t.s, {800, 600});
    CHECK(t.sv().maxScroll.y == 0.0f);
    CHECK(std::ranges::count(uiDrawOrder(t.s), bar) == 0);
    t.s.get<UiScrollbar>(bar)->autoHide = false;
    CHECK(std::ranges::count(uiDrawOrder(t.s), bar) == 1);
}

TEST_CASE("ui: undo inside a text field: words, deletions, pastes and caret moves are steps; redo") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Field", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {300, 40}));
    s.set<UiButton>(field);
    s.set<UiTextInput>(field);
    UiTextInput& ti = *s.get<UiTextInput>(field);
    updateUi(s, {800, 600});
    updateUiInput(s, at({50, 20}, true, true, false));
    updateUiInput(s, at({50, 20}, false, false, true));
    REQUIRE(ti.editing);
    const auto type = [&](const char* text) { updateUiInput(s, typing(text)); };
    const auto undo = [&] { return updateUiInput(s, editKeys([](UiInput::Edit& e) { e.undo = true; })); };
    const auto redo = [&] { updateUiInput(s, editKeys([](UiInput::Edit& e) { e.redo = true; })); };
    for (const char* ch : {"H", "e", "l", "l", "o", " ", "w", "o", "r", "l", "d"}) type(ch);
    CHECK(ti.text == "Hello world");
    const UiFrame f = undo(); // the second word
    CHECK(ti.text == "Hello");
    CHECK(ti.caret == 5);
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].kind == UiEvent::Kind::ValueChanged);
    undo(); // the first
    CHECK(ti.text.empty());
    CHECK(undo().events.empty()); // nothing left
    redo();
    CHECK(ti.text == "Hello");
    redo();
    CHECK(ti.text == "Hello world");

    // Deleting is a step of its own; a caret move ends a step.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.backspace = true; }));
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.backspace = true; }));
    CHECK(ti.text == "Hello wor");
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.home = true; }));
    type("A");
    type("h");
    CHECK(ti.text == "AhHello wor");
    undo();
    CHECK(ti.text == "Hello wor");
    undo();
    CHECK(ti.text == "Hello world");
    // A paste is one step; a new edit drops the redo.
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.paste = true;
        e.pasteText = "!!";
    }));
    CHECK(ti.text == "Hello world!!");
    undo();
    CHECK(ti.text == "Hello world");
    type("?");
    redo(); // nothing to redo after a new edit
    CHECK(ti.text == "Hello world?");

    // The keys: Cmd/Ctrl+Z, with Shift (or Ctrl+Y) to redo.
    platform::InputState input;
    platform::Event e;
    e.type = platform::EventType::KeyDown;
    e.key = platform::Key::LeftCtrl;
    input.handle(e);
    e.key = platform::Key::Z;
    input.handle(e);
    UiInput keysIn;
    UiPadMemory pad;
    readUiKeys(input, pad, keysIn);
    CHECK(keysIn.edit.undo);
    CHECK_FALSE(keysIn.edit.redo);
    e.key = platform::Key::LeftShift;
    input.handle(e);
    UiInput shifted;
    readUiKeys(input, pad, shifted);
    CHECK(shifted.edit.redo);
}

TEST_CASE("ui: multi-line text inputs: new lines, submit, Up and Down, the line's ends, clicks, scrolling") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Notes", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {300, 60}));
    s.set<UiButton>(field);
    UiText t;
    t.text = "";
    t.size = 20;
    s.set(field, t);
    UiTextInput ti0;
    ti0.multiline = true;
    s.set(field, ti0);
    UiTextInput& ti = *s.get<UiTextInput>(field);
    const auto draw = [&] {
        render::RenderWorld world;
        updateUi(s, {800, 600}, &world, nullptr, &fonts);
        return world.ui;
    };
    draw();
    updateUiInput(s, at({150, 120}, true, true, false));
    updateUiInput(s, at({150, 120}, false, false, true));
    draw();
    REQUIRE(ti.editing);
    updateUiInput(s, typing("one"));
    UiFrame f = updateUiInput(s, editKeys([](UiInput::Edit& e) { e.enter = true; }));
    CHECK(f.events.size() == 1); // the change, not a submit
    CHECK(ti.editing);
    updateUiInput(s, typing("two"));
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.enter = true; }));
    updateUiInput(s, typing("three"));
    CHECK(ti.text == "one\ntwo\nthree");
    draw();

    // Up from the end of "three" goes to the line above, near the same x; again to the first.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.up = true; }));
    draw();
    CHECK(ti.caret == 7); // after "two" (x of "thr" is past "two")
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.up = true;
        e.shift = true;
    }));
    draw();
    CHECK(ti.caret == 3); // after "one"
    CHECK(ti.anchor == 7); // Shift: selecting
    // Home and End: the line's ends.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.home = true; }));
    draw();
    CHECK(ti.caret == 0);
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.down = true; }));
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.end = true; }));
    draw();
    CHECK(ti.caret == 7);
    // Below the last line: the end; above the first: the start.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.down = true; }));
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.down = true; }));
    draw();
    CHECK(ti.caret == 13);

    // Three lines of 20 in 60 units: the field scrolls to keep the caret in view.
    CHECK(ti.scroll > 0.0f);
    // A click on the first line's start, while scrolled.
    updateUiInput(s, editKeys([](UiInput::Edit& e) { e.docStart = true; }));
    draw();
    CHECK(ti.caret == 0);
    CHECK(ti.scroll == 0.0f);
    updateUiInput(s, at({101, 105}, true, true, false));
    updateUiInput(s, at({101, 105}, false, false, true));
    draw();
    CHECK(ti.caret == 0);

    // Cmd/Ctrl+Enter submits (the gamepad's south button too).
    f = updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.enter = true;
        e.command = true;
    }));
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].kind == UiEvent::Kind::Submit);
    CHECK(ti.text == "one\ntwo\nthree");
    // A paste keeps its line breaks; a one-line field drops them.
    ti.editing = true;
    ti.caret = ti.anchor = 13;
    updateUiInput(s, editKeys([](UiInput::Edit& e) {
        e.paste = true;
        e.pasteText = "\nfour";
    }));
    CHECK(ti.text == "one\ntwo\nthree\nfour");
}

TEST_CASE("text: caret positions for every character, across line breaks and wrapping") {
    Project p;
    render::FontCache fonts;
    fonts.init(nullptr, &p.db);
    render::FontCache::Entry* e = fonts.defaultFont();
    REQUIRE(e);
    render::TextStyle style;
    style.size = 20;
    const render::TextLayout a = render::layoutText(*e->font, "ab\ncd", style);
    REQUIRE(a.carets.size() == 6);
    CHECK(a.carets[0].line == 0);
    CHECK(a.carets[0].x == 0.0f);
    CHECK(a.carets[2].line == 0); // the line break: at the end of its line
    CHECK(a.carets[2].x > a.carets[1].x);
    CHECK(a.carets[3].line == 1);
    CHECK(a.carets[3].x == 0.0f);
    CHECK(a.carets[5].line == 1);
    style.wrap = true;
    const render::TextLayout w = render::layoutText(*e->font, "word word word", style, {70, 0});
    CHECK(w.lines.size() > 1);
    CHECK(w.carets.size() == 15);
    CHECK(w.carets.back().line == w.lines.size() - 1);
    CHECK(w.carets[5].line == 1); // the second word starts the second line
    CHECK(w.carets[5].x == 0.0f);
}

TEST_CASE("ui: tweens: easing, move, scale, fade and tint drawn over the element, on show, events and scripts") {
    CHECK(uiEase(UiEase::Linear, 0.25f) == 0.25f);
    CHECK(uiEase(UiEase::Out, 0.5f) > 0.5f);
    CHECK(uiEase(UiEase::In, 0.5f) < 0.5f);
    CHECK(uiEase(UiEase::Back, 0.6f) > 1.0f); // overshoots
    for (const UiEase e : {UiEase::In, UiEase::Out, UiEase::InOut, UiEase::Back, UiEase::Bounce, UiEase::Elastic}) {
        CHECK(uiEase(e, 0.0f) == doctest::Approx(0.0f));
        CHECK(uiEase(e, 1.0f) == doctest::Approx(1.0f));
    }

    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId menu = s.create("Menu", canvas);
    s.set(menu, rect({0, 0}, {0, 0}, {0, 0}, {100, 100}, {200, 100}));
    s.set(menu, plain());
    const EntityId child = s.create("Child", menu);
    s.set(child, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {20, 20}));
    s.set(child, plain());
    UiTween tw;
    UiTweenTrack move; // from 40 below to its place, linear over 1 s
    move.from = {0, 40};
    move.ease = UiEase::Linear;
    move.duration = 1.0f;
    UiTweenTrack fade;
    fade.property = UiTweenProperty::Fade;
    fade.ease = UiEase::Linear;
    fade.duration = 1.0f;
    tw.tracks = {move, fade};
    s.set(menu, tw);
    const auto draw = [&] {
        render::RenderWorld w;
        updateUi(s, {800, 600}, &w);
        return w.ui;
    };
    // Not played yet (the editor): as designed.
    std::vector<render::UiQuad> q = draw();
    CHECK(near(q[0].rect, {100, 100, 200, 100}));
    // Shown in the game: plays. Half way: 20 below, half faded; the child moves with it.
    UiInput half;
    half.dt = 0.0f;
    updateUiInput(s, half); // starts (shown)
    half.dt = 0.5f;
    updateUiInput(s, half);
    q = draw();
    CHECK(near(q[0].rect, {100, 120, 200, 100}));
    CHECK(near(q[1].rect, {100, 120, 20, 20}));
    CHECK(q[0].color.w == doctest::Approx(0.5f));
    updateUiInput(s, half);
    updateUiInput(s, half);
    q = draw();
    CHECK(near(q[0].rect, {100, 100, 200, 100})); // done: holds its end
    CHECK(q[0].color.w == doctest::Approx(1.0f));
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 2);
    // Hidden and shown again: plays again.
    s.info(menu).active = false;
    updateUiInput(s, half);
    s.info(menu).active = true;
    half.dt = 0.0f;
    updateUiInput(s, half);
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 1);
    // Reverse: from its end back to its start.
    uiTweenPlay(*s.get<UiTween>(menu), true);
    half.dt = 0.25f;
    updateUiInput(s, half);
    q = draw();
    CHECK(near(q[0].rect, {100, 110, 200, 100}));
    uiTweenStop(*s.get<UiTween>(menu));
    q = draw();
    CHECK(near(q[0].rect, {100, 100, 200, 100}));

    // Scale from its centre and a tint; ping-pong.
    UiTween& t2 = *s.get<UiTween>(menu);
    t2.tracks.clear();
    UiTweenTrack grow;
    grow.property = UiTweenProperty::Scale;
    grow.from = {1, 1};
    grow.to = {2, 2};
    grow.ease = UiEase::Linear;
    grow.duration = 1.0f;
    grow.loop = UiTweenLoop::PingPong;
    UiTweenTrack tint;
    tint.property = UiTweenProperty::Color;
    tint.fromColor = {1, 1, 1, 1};
    tint.toColor = {1, 0, 0, 1};
    tint.ease = UiEase::Linear;
    tint.duration = 1.0f;
    t2.tracks = {grow, tint};
    uiTweenPlay(t2);
    half.dt = 1.0f;
    updateUiInput(s, half);
    q = draw();
    CHECK(near(q[0].rect, {0, 50, 400, 200})); // twice the size about (200, 150)
    CHECK(q[0].color.y == doctest::Approx(0.0f));
    updateUiInput(s, half); // ping-pong: back
    q = draw();
    CHECK(near(q[0].rect, {100, 100, 200, 100}));

    // On an event: a button's click plays it.
    s.set<UiButton>(menu);
    t2.start = UiTweenStart::OnEvent;
    t2.trigger = UiEventKind::Click;
    uiTweenStop(t2);
    updateUi(s, {800, 600});
    updateUiInput(s, at({150, 150}, true, true, false));
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 0);
    updateUiInput(s, at({150, 150}, false, false, true));
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 1);
}

TEST_CASE("ui: ui.play, ui.reverse and ui.stop from Lua") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    s.set<UiCanvas>(canvas);
    const EntityId menu = s.create("Menu", canvas);
    s.set<UiRect>(menu);
    UiTween tw;
    tw.start = UiTweenStart::ByScript;
    tw.tracks.push_back({});
    s.set(menu, tw);
    const EntityId game = s.create("Game");
    addScript(s, game, ScriptLanguage::Lua, "game.lua");
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, [](const std::string&) -> std::optional<std::string> {
        return "function on_start(self) game.state.ok = ui.play('Menu') and not ui.play('Nobody') end";
    });
    lua.startScripts();
    lua.update(1.0f / 60.0f);
    CHECK(lua.execute("game.state.ok").text == "true");
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 1);
    CHECK_FALSE(s.get<UiTween>(menu)->tracks[0].reversed);
    lua.execute("ui.reverse('Menu')");
    CHECK(s.get<UiTween>(menu)->tracks[0].reversed);
    lua.execute("ui.stop('Menu')");
    CHECK(s.get<UiTween>(menu)->tracks[0].state == 0);
}

TEST_CASE("ui: the on-screen keyboard: a gamepad opens it on a text input, types, shifts, deletes, submits, cancels") {
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId field = s.create("Name", canvas);
    s.set(field, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {300, 40}));
    s.set<UiButton>(field);
    s.set<UiTextInput>(field);
    const EntityId kb = s.create("Keyboard", canvas);
    s.set(kb, rect({0, 0}, {0, 0}, {0, 0}, {0, 200}, {400, 100}));
    s.set<UiKeyboard>(kb);
    s.info(kb).active = false;
    const auto key = [&](const char* name, float x, UiKeyAction action, const char* text) {
        const EntityId k = s.create(name, kb);
        s.set(k, rect({0, 0}, {0, 0}, {0, 0}, {x, 0}, {40, 40}));
        s.set<UiButton>(k);
        s.set(k, UiKeyboardKey{action, text});
        return k;
    };
    const EntityId a = key("A", 0, UiKeyAction::Character, "a");
    const EntityId b = key("B", 50, UiKeyAction::Character, "b");
    const EntityId shift = key("Shift", 100, UiKeyAction::Shift, "");
    const EntityId back = key("Back", 150, UiKeyAction::Backspace, "");
    const EntityId done = key("Done", 200, UiKeyAction::Done, "");
    UiTextInput& ti = *s.get<UiTextInput>(field);
    const auto pad = [] {
        UiInput in;
        in.submit = true;
        in.edit.padSubmit = true;
        return in;
    };
    const auto press = [&](EntityId k) { // focus a key, then the south button
        for (const EntityId e : s.all())
            if (UiButton* bt = s.get<UiButton>(e)) bt->focused = e == k;
        return updateUiInput(s, pad());
    };
    updateUi(s, {800, 600});
    updateUiInput(s, keys(false, false, false, false, true)); // Tab: the field
    REQUIRE(focusedButton(s) == field);
    // The south button on the field: editing, the keyboard shown with its first key focused.
    updateUiInput(s, pad());
    CHECK(ti.editing);
    CHECK(s.info(kb).active);
    CHECK(s.get<UiKeyboard>(kb)->open);
    CHECK(focusedButton(s) == a);
    updateUi(s, {800, 600});
    UiFrame f = updateUiInput(s, pad()); // types "a"; doesn't submit
    CHECK(ti.text == "a");
    CHECK(ti.editing);
    updateUiInput(s, keys(false, false, false, true)); // the D-pad moves along the keys
    CHECK(focusedButton(s) == b);
    press(shift);
    CHECK(s.get<UiKeyboard>(kb)->shift);
    press(b);
    CHECK(ti.text == "aB");
    CHECK_FALSE(s.get<UiKeyboard>(kb)->shift); // for one character
    press(back);
    CHECK(ti.text == "a");
    f = press(done);
    CHECK_FALSE(ti.editing);
    bool submitted = false;
    for (const UiEvent& e : f.events) submitted |= e.kind == UiEvent::Kind::Submit && e.element == field;
    CHECK(submitted);
    CHECK_FALSE(s.info(kb).active);
    CHECK(focusedButton(s) == field); // back to the field
    // Again, then East cancels: no submit, the text kept.
    updateUiInput(s, pad());
    CHECK(s.info(kb).active);
    UiInput east;
    east.cancel = true;
    f = updateUiInput(s, east);
    CHECK_FALSE(ti.editing);
    CHECK_FALSE(s.info(kb).active);
    CHECK(ti.text == "a");
    for (const UiEvent& e : f.events) CHECK(e.kind != UiEvent::Kind::Submit);
    // A mouse click on the field doesn't bring the keyboard.
    updateUi(s, {800, 600});
    updateUiInput(s, at({50, 20}, true, true, false));
    updateUiInput(s, at({50, 20}, false, false, true));
    CHECK(ti.editing);
    CHECK_FALSE(s.info(kb).active);
    (void)done;
}

TEST_CASE("ui: world canvases: drawn as sprites at their object's place, lit or not, clicked through the camera") {
    Scene s;
    const EntityId screenCanvas = s.create("HUD");
    UiCanvas hud;
    hud.scaleMode = UiScaleMode::ConstantPixels;
    s.set(screenCanvas, hud);
    const EntityId hudPanel = s.create("Panel", screenCanvas);
    s.set(hudPanel, rect({0, 0}, {0, 0}, {0, 0}, {0, 0}, {100, 40}));
    s.set(hudPanel, plain());

    // A 20 x 4 canvas at (5, 3), 10 canvas units per world unit: 2 x 0.4 world units, centred there.
    const EntityId bar = s.create("Health Bar");
    s.transform(bar).position = {5, 3, 0};
    UiCanvas wc;
    wc.renderMode = UiRenderMode::World;
    wc.resolution = {20, 4};
    wc.pixelsPerUnit = 10;
    wc.order = 4500;
    s.set(bar, wc);
    const EntityId track = s.create("Track", bar);
    s.set(track, rect({0, 0}, {1, 1}, {.5f, .5f}, {0, 0}, {0, 0}));
    s.set(track, plain());
    s.set<UiButton>(track);
    const EntityId fill = s.create("Fill", track);
    s.set(fill, rect({0, 0}, {.5f, 1}, {0, .5f}, {0, 0}, {0, 0})); // the left half
    s.set(fill, plain());

    render::RenderWorld w;
    updateUi(s, {800, 600}, &w);
    REQUIRE(w.ui.size() == 1); // the HUD's panel: screen UI as before
    REQUIRE(w.sprites.size() == 2);
    CHECK(w.sprites[0].center.x == doctest::Approx(5.0f));
    CHECK(w.sprites[0].center.y == doctest::Approx(3.0f));
    CHECK(w.sprites[0].size.x == doctest::Approx(2.0f));
    CHECK(w.sprites[0].size.y == doctest::Approx(0.4f));
    CHECK(w.sprites[1].center.x == doctest::Approx(4.5f)); // the fill: the left half
    CHECK(w.sprites[1].size.x == doctest::Approx(1.0f));
    CHECK(w.sprites[0].order == 4500);
    CHECK(w.sprites[0].emissive == 1.0f); // not lit
    s.get<UiCanvas>(bar)->lit = true;
    w.clear();
    updateUi(s, {800, 600}, &w);
    CHECK(w.sprites[0].emissive == 0.0f);

    // The Scene view: world canvases only.
    render::RenderWorld sceneView;
    drawWorldUi(s, sceneView);
    CHECK(sceneView.ui.empty());
    CHECK(sceneView.sprites.size() == 2);
    // The designer shows a world canvas like a screen one.
    w.clear();
    updateUi(s, {200, 40}, &w, nullptr, nullptr, bar);
    CHECK(w.sprites.empty());
    CHECK(w.ui.size() == 2);

    // Clicks through the camera: centred on (5, 3) at 100 screen pixels per world unit on 800 x 600.
    updateUi(s, {800, 600});
    UiInput in = at({400, 300}, true, true, false);
    in.world = {true, {5, 3}, 100.0f, {800, 600}};
    updateUiInput(s, in);
    CHECK(s.get<UiButton>(track)->pressed);
    in = at({400, 300}, false, false, true);
    in.world = {true, {5, 3}, 100.0f, {800, 600}};
    const UiFrame f = updateUiInput(s, in);
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].element == track);
    UiInput away = at({400, 100}, false, false, false); // 2 world units above: not on it
    away.world = in.world;
    updateUiInput(s, away);
    CHECK_FALSE(s.get<UiButton>(track)->hovered);
    UiInput noCamera = at({400, 300}, false, false, false);
    updateUiInput(s, noCamera);
    CHECK_FALSE(s.get<UiButton>(track)->hovered);
    // Not a keyboard or gamepad stop.
    CHECK(uiSelectables(s).empty());
}

TEST_CASE("ui: turned elements: drawn, clicked and clipped as they're shown, with what's on them (D-440)") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId card = s.create("Card", canvas); // its middle at (200, 200)
    s.set(card, rect({0, 0}, {0, 0}, {.5f, .5f}, {200, 200}, {200, 40}));
    s.set(card, plain());
    s.set<UiButton>(card);
    const EntityId badge = s.create("Badge", card); // at its right end
    s.set(badge, rect({1, .5f}, {1, .5f}, {.5f, .5f}, {0, 0}, {20, 20}));
    s.set(badge, plain());
    const auto draw = [&] {
        render::RenderWorld w;
        updateUi(s, {800, 600}, &w);
        return w.ui;
    };
    const auto middle = [](const render::UiQuad& q) { return vec2{q.rect.x + q.rect.z * 0.5f, q.rect.y + q.rect.w * 0.5f}; };
    const auto close = [](vec2 a, vec2 b) { return std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f; };
    std::vector<render::UiQuad> q = draw();
    CHECK(q[0].rotation == 0.0f);
    CHECK(q[0].edges == 0);

    // A quarter turn, counter-clockwise: its right end goes up, and the badge on it too.
    s.get<UiRect>(card)->rotation = 90.0f;
    q = draw();
    REQUIRE(q.size() == 2);
    CHECK(close(middle(q[0]), {200, 200}));
    CHECK(close(middle(q[1]), {200, 100}));
    CHECK(q[1].rotation == doctest::Approx(-3.14159265f / 2));
    CHECK(q[0].rect.z == doctest::Approx(200.0f)); // its own size, turned by the shader
    CHECK(q[0].edges == 15);
    CHECK(near(s.get<UiRect>(card)->screenRect, {100, 180, 200, 40})); // layout knows nothing of it
    CHECK(close(uiShownCenter(*s.get<UiRect>(badge)), {200, 100}));
    CHECK(near(uiShownBounds(s.get<UiRect>(card)->screenRect, {s.get<UiRect>(card)->turned}), {180, 100, 40, 200}));
    // The badge turns in itself as well, around its own pivot.
    s.get<UiRect>(badge)->rotation = -90.0f;
    s.get<UiRect>(badge)->pivot = {0, 0};
    q = draw();
    CHECK(q[1].rotation == doctest::Approx(0.0f));
    s.get<UiRect>(badge)->rotation = 0.0f;
    s.get<UiRect>(badge)->pivot = {.5f, .5f};
    draw();

    // Clicks go to where it's seen, and not to where it was.
    CHECK(updateUiInput(s, at({200, 280}, false, false, false)).pointerOverUi);
    CHECK_FALSE(updateUiInput(s, at({280, 200}, false, false, false)).pointerOverUi);

    // Moving the pivot or the anchors leaves a turned element where it's seen.
    s.get<UiRect>(card)->rotation = 30.0f;
    draw();
    const vec2 before = uiShownCenter(*s.get<UiRect>(badge));
    setAnchors(*s.get<UiRect>(card), {0, 0, 800, 600}, {0, 0}, {1, 0}, {0, 1});
    draw();
    CHECK(close(uiShownCenter(*s.get<UiRect>(badge)), before));

    // Any turns inside each other, out and back.
    const UiTurn a = UiTurn::about({30, -7}, 25.0f), b = UiTurn::about({-3, 90}, -140.0f);
    CHECK(close(a.then(b).shown({5, 6}), b.shown(a.shown({5, 6}))));
    CHECK(close(a.then(b).laidOut(a.then(b).shown({5, 6})), {5, 6}));
}

TEST_CASE("ui: sliders, scroll views and their contents work when they're turned") {
    ScrollScene t;
    UiRect& view = *t.s.get<UiRect>(t.view);
    view.pivot = {.5f, .5f};
    view.position = {200, 150};
    view.rotation = 90.0f; // 200 x 100 becomes 100 x 200 around (200, 150)
    render::RenderWorld w;
    updateUi(t.s, {800, 600}, &w);
    REQUIRE(w.ui.size() == 4); // the view, and what its 100 units show
    CHECK(near(w.ui[1].turnedClip, {100, 100, 200, 100}));
    CHECK(w.ui[1].clip.z < 0.0f);
    CHECK(w.ui[0].turnedClip.z < 0.0f);
    CHECK(near(uiClip(t.s, t.items[0]), {150, 50, 100, 200}));
    // The first item is the left 40 pixels now; past the view's end there's nothing to hit.
    updateUiInput(t.s, at({160, 240}, true, true, false));
    CHECK(t.s.get<UiButton>(t.items[0])->pressed);
    // Dragging along its own way down (to the right, turned) scrolls.
    updateUiInput(t.s, at({140, 240}, true, false, false));
    CHECK(t.sv().scroll.y == doctest::Approx(20.0f));
    updateUiInput(t.s, at({140, 240}, false, false, true));
    CHECK_FALSE(uiShownThrough(t.s, t.items[5], {260, 150}));
    CHECK(uiShownThrough(t.s, t.items[5], {240, 150}));

    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId slider = s.create("Slider", canvas);
    s.set(slider, rect({0, 0}, {0, 0}, {0, 0}, {100, 300}, {200, 20}));
    s.get<UiRect>(slider)->rotation = 90.0f; // up from (100, 300)
    s.set(slider, plain());
    s.set<UiButton>(slider);
    s.set<UiSlider>(slider);
    updateUi(s, {800, 600});
    updateUiInput(s, at({110, 250}, true, true, false));
    CHECK(s.get<UiSlider>(slider)->value == doctest::Approx(0.25f));
}

TEST_CASE("ui: a tween turns its element, on its own Rotation, and less motion leaves it still") {
    registerReflection();
    Scene s;
    const EntityId canvas = s.create("Canvas");
    UiCanvas c;
    c.scaleMode = UiScaleMode::ConstantPixels;
    s.set(canvas, c);
    const EntityId card = s.create("Card", canvas);
    s.set(card, rect({0, 0}, {0, 0}, {.5f, .5f}, {200, 200}, {200, 40}));
    s.get<UiRect>(card)->rotation = 30.0f;
    s.set(card, plain());
    s.set<UiButton>(card);
    UiTweenTrack spin;
    spin.property = UiTweenProperty::Rotate;
    spin.toAngle = 120.0f;
    spin.ease = UiEase::Linear;
    spin.duration = 1.0f;
    UiTween tw;
    tw.tracks = {spin};
    s.set(card, tw);
    UiInput in;
    in.dt = 0.0f;
    updateUi(s, {800, 600});
    updateUiInput(s, in);
    in.dt = 0.5f;
    updateUiInput(s, in);
    render::RenderWorld w;
    updateUi(s, {800, 600}, &w);
    CHECK(w.ui[0].rotation == doctest::Approx(-3.14159265f / 2)); // 30 and half of 120
    CHECK(updateUiInput(s, at({200, 280}, false, false, false)).pointerOverUi); // clicks follow
    accessibility().reduceMotion = true;
    w.clear();
    updateUi(s, {800, 600}, &w);
    accessibility().reduceMotion = false;
    CHECK(w.ui[0].rotation == doctest::Approx(-3.14159265f / 6));
}
