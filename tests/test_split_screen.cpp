// A split screen's parts (TODO 9.6, D-452): whose they are, and what follows from their size.
#include <ayana/scene/CameraFollow.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Ui.h>
#include <doctest/doctest.h>

#include <cmath>

using namespace ayana;
using namespace ayana::scene;

namespace {
CameraComponent& camera(Scene& s, const char* name, math::vec2 at = {0, 0}, math::vec2 size = {1, 1}, CameraComponent::Mode mode = CameraComponent::Mode::Perspective) {
    CameraComponent c;
    c.mode = mode;
    c.screenPosition = at;
    c.screenSize = size;
    return s.set(s.create(name), c);
}
} // namespace

TEST_CASE("split screen: cameras with all of the screen don't split it, and the parts are in order") {
    Scene s;
    CHECK(s.screenParts().empty());
    camera(s, "First");
    camera(s, "Second");
    CHECK(s.screenParts().empty()); // as it always was: the first one shows
    camera(s, "Map", {0.75f, 0}, {0.25f, 0.25f});
    const auto parts = s.screenParts();
    REQUIRE(parts.size() == 2);
    CHECK(s.name(parts[0].camera) == "First"); // behind
    CHECK(s.name(parts[1].camera) == "Map");
    CHECK(s.name(s.screenPartAt({0.9f, 0.1f}).camera) == "Map");
    CHECK(s.name(s.screenPartAt({0.9f, 0.5f}).camera) == "First");
}

TEST_CASE("split screen: who has no part, and parts past the edge") {
    Scene s;
    camera(s, "Left", {0, 0}, {0.5f, 1});
    CameraComponent& right = camera(s, "Right", {0.5f, 0}, {0.8f, 1});
    REQUIRE(s.screenParts().size() == 2);
    CHECK(s.screenParts()[1].area.z == 0.5f);
    right.drawsInto = "monitor.picture";
    CHECK(s.screenParts().size() == 1);
    right.drawsInto.clear();
    right.enabled = false;
    CHECK(s.screenParts().size() == 1);
    right.enabled = true;
    right.screenPosition = {1, 0};
    CHECK(s.screenParts().size() == 1);
}

TEST_CASE("split screen: parts meet, whatever the size of the window") {
    for (int width = 1279; width < 1300; ++width) {
        const math::vec2 screen{static_cast<float>(width), 721.0f};
        float x = 0.0f;
        for (int i = 0; i < 3; ++i) {
            const float third = 1.0f / 3.0f;
            const math::vec4 px = Scene::ScreenPart{.area = {static_cast<float>(i) * third, 0, third, 1}}.pixels(screen);
            CHECK(px.x == x);
            x = px.x + px.z;
            CHECK(px.w == 721.0f);
        }
        CHECK(x == screen.x);
    }
}

TEST_CASE("split screen: a following camera keeps its own part inside the level, and the pointer reaches world UI through it") {
    Scene s;
    const auto flat = CameraComponent::Mode::Orthographic2D;
    for (const bool right : {false, true}) {
        CameraComponent& c = camera(s, right ? "Right" : "Left", {right ? 0.5f : 0.0f, 0}, {0.5f, 1}, flat);
        c.viewHeight = 10;
        c.pixelPerfect = false;
    }
    const EntityId player = s.create("Player"), id = s.screenParts()[1].camera;
    CameraFollow2D f;
    f.target = player;
    f.smoothing = {};
    f.useBounds = true;
    f.boundsMin = {0, -50};
    f.boundsMax = {100, 50};
    s.set(id, f);
    updateCameraFollow(s, 1.0f / 60.0f, {1000, 500}, 1.0f); // its part is 500 x 500, so 10 units wide
    CHECK(std::abs(s.transform(id).position.x - 5.0f) < 0.01f);
    UiInput in;
    in.pointer = {750, 250}; // the middle of the right part: where its camera looks
    lookThroughPointer(s, in, {1000, 500}, 1.0f);
    REQUIRE(in.world.valid);
    const float x = in.world.center.x + (in.pointer.x - in.world.screen.x * 0.5f) / in.world.pixelsPerUnit;
    CHECK(std::abs(x - 5.0f) < 0.01f);
}

TEST_CASE("fixed resolution: whole steps in the middle of any window, and smaller only where it doesn't fit (TODO 9.10, D-458)") {
    Scene s;
    CameraComponent& c = camera(s, "Camera", {0, 0}, {1, 1}, CameraComponent::Mode::Orthographic2D);
    CHECK(s.screenParts().empty());
    c.resolution = {320, 180};
    const EntityId id = s.mainCamera();
    const auto in = [&](math::vec2 screen) { return s.screenPartOf(id).pixels(screen); };
    CHECK(in({1920, 1080}) == math::vec4{0, 0, 1920, 1080});
    CHECK(in({1366, 768}) == math::vec4{43, 24, 1280, 720});
    CHECK(in({1000, 1700}) == math::vec4{20, 580, 960, 540}); // a phone held upright
    CHECK(in({160, 200}) == math::vec4{0, 55, 160, 90});
    // All of it is seen, whatever the window.
    for (const math::vec2 screen : {math::vec2{1366, 768}, {1000, 1700}, {160, 200}, {333, 181}})
        for (const float density : {1.0f, 2.0f}) {
            const math::vec4 px = in(screen);
            render::Camera2D flat;
            REQUIRE(s.mainCamera2D(flat, px.w / density));
            const math::vec4 seen = flat.visibleRect(static_cast<u32>(px.z), static_cast<u32>(px.w), density);
            CHECK(seen.z - seen.x == doctest::Approx(20.0f));
            CHECK(seen.w - seen.y == doctest::Approx(11.25f));
        }
    c.pixelPerfect = false; // as large as fits
    CHECK(in({1366, 800}) == math::vec4{0, 16, 1366, 768});
    c.pixelPerfect = true;
    c.drawSmall = true;
    CHECK(s.screenPartOf(id).drawnSize({1366, 768}) == math::vec2{320, 180});
    CHECK(s.screenPartOf(id).drawnSize({160, 200}) == math::vec2{160, 90});
    // In a part of a split screen: in the middle of it.
    c.screenSize = {0.5f, 1};
    CHECK(in({1366, 768}) == math::vec4{21, 204, 640, 360});
    // Not for 3D, nor in a camera picture.
    c.screenSize = {1, 1};
    c.mode = CameraComponent::Mode::Perspective;
    CHECK(s.screenParts().empty());
    c.mode = CameraComponent::Mode::Orthographic2D;
    c.drawsInto = "map.picture";
    CHECK(s.screenParts().empty());
}

TEST_CASE("fixed resolution: the UI is on the picture or on all of the window, and the pointer finds both and the world (D-458)") {
    Scene s;
    CameraComponent& c = camera(s, "Camera", {0, 0}, {1, 1}, CameraComponent::Mode::Orthographic2D);
    c.resolution = {320, 180};
    const EntityId id = s.create("HUD"), corner = s.create("Corner", id);
    UiCanvas canvas;
    canvas.resolution = {320, 180};
    s.set(id, canvas);
    UiRect r;
    r.anchorMin = r.anchorMax = r.pivot = {0, 0};
    r.position = {10, 5};
    r.size = {20, 10};
    s.set(corner, r);
    const math::vec2 screen{1366, 768};
    updateUi(s, screen);
    CHECK(s.get<UiRect>(corner)->screenRect == math::vec4{43 + 40, 24 + 20, 80, 40}); // four screen pixels for one
    s.get<UiCanvas>(id)->insideBars = false;
    updateUi(s, screen);
    CHECK(s.get<UiRect>(corner)->screenRect.x < 50);
    UiInput in;
    in.pointer = {43, 24}; // the picture's corner
    lookThroughPointer(s, in, screen, 1.0f);
    REQUIRE(in.world.valid);
    CHECK(in.world.center.x + (in.pointer.x - screen.x * 0.5f) / in.world.pixelsPerUnit == doctest::Approx(-10.0f));
    CHECK(in.world.center.y - (in.pointer.y - screen.y * 0.5f) / in.world.pixelsPerUnit == doctest::Approx(5.625f));
}

TEST_CASE("fixed resolution: drawn small, a following camera moves in the picture's own pixels (D-458)") {
    Scene s;
    CameraComponent& c = camera(s, "Camera", {0, 0}, {1, 1}, CameraComponent::Mode::Orthographic2D);
    c.resolution = {320, 180};
    c.drawSmall = true;
    const EntityId id = s.mainCamera(), player = s.create("Player");
    CameraFollow2D f;
    f.target = player;
    s.set(id, f);
    for (int i = 1; i < 60; ++i) {
        s.transform(player).position.x = static_cast<float>(i) * 0.0371f;
        updateCameraFollow(s, 1.0f / 60.0f, {1920, 1080}, 1.0f);
        const float away = (s.transform(player).position.x - s.transform(id).position.x) * 16.0f, at = s.transform(id).position.x * 16.0f;
        CHECK((std::abs(at - std::round(at)) < 1e-3f || std::abs(away - std::round(away)) < 1e-3f));
    }
}
