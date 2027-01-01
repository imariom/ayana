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
