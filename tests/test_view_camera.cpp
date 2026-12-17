// Turning, sliding and zooming a 3D view (TODO 2.10), and the hull a Convex collider's outline shows. No GPU.
#include <ayana/render/Camera.h>
#include <ayana/scene/Physics3D.h>
#include <doctest/doctest.h>

#include <algorithm>

using namespace ayana;
using platform::EventType;
using platform::Key;
using platform::MouseButton;

namespace {
platform::Event button(EventType type, MouseButton b) {
    platform::Event e;
    e.type = type;
    e.mouseButton = b;
    return e;
}
platform::Event move(float dx, float dy) {
    platform::Event e;
    e.type = EventType::MouseMove;
    e.dx = dx;
    e.dy = dy;
    return e;
}
platform::Event key(EventType type, Key k) {
    platform::Event e;
    e.type = type;
    e.key = k;
    return e;
}
platform::Event wheel(float y) {
    platform::Event e;
    e.type = EventType::MouseWheel;
    e.wheelY = y;
    return e;
}
// Where a place is in the picture.
math::vec2 seen(const render::Camera& c, math::vec3 p) {
    const math::vec4 q = c.projection(1.5f) * c.view() * math::vec4(p, 1.0f);
    return {q.x / q.w, q.y / q.w};
}
} // namespace

TEST_CASE("view camera: orbiting keeps its distance and the pivot's place in the picture, and stops short of the poles") {
    render::Camera camera;
    const math::vec3 pivot{1.0f, 0.5f, -2.0f};
    const float away = math::length(camera.position - pivot);
    const math::vec2 at = seen(camera, pivot);
    for (int i = 0; i < 40; ++i) render::orbit(camera, pivot, 0.3f, 0.2f); // up and over, if it could
    CHECK(math::length(camera.position - pivot) == doctest::Approx(away).epsilon(0.001));
    CHECK(math::length(seen(camera, pivot) - at) < 1e-2f);
    CHECK(camera.up().y > 0.0f);
    CHECK(std::abs(camera.right().y) < 1e-3f); // level
}

TEST_CASE("view camera: Alt and the left mouse turn it, the middle one slides it, the wheel brings it closer") {
    render::Camera camera;
    render::OrbitCameraController orbit;
    platform::InputState input;
    const math::vec3 pivot{};
    const auto frame = [&](std::initializer_list<platform::Event> events, bool active = true) {
        input.beginFrame();
        for (const platform::Event& e : events) input.handle(e);
        return orbit.update(camera, input, active, [&] { return pivot; });
    };
    const math::vec3 start = camera.position;
    CHECK_FALSE(frame({button(EventType::MouseButtonDown, MouseButton::Left), move(40, 0)})); // a click without Alt is for picking
    CHECK(camera.position == start);
    frame({button(EventType::MouseButtonUp, MouseButton::Left)});

    CHECK_FALSE(frame({key(EventType::KeyDown, Key::LeftAlt), button(EventType::MouseButtonDown, MouseButton::Left), move(40, 0)}, false)); // elsewhere
    frame({button(EventType::MouseButtonUp, MouseButton::Left)});
    CHECK(camera.position == start);
    CHECK(frame({button(EventType::MouseButtonDown, MouseButton::Left)}));
    CHECK(frame({move(50, 0)}, false)); // goes on outside the view
    CHECK(camera.position.x < -0.5f);
    CHECK(math::length(camera.position) == doctest::Approx(math::length(start)).epsilon(0.001));
    CHECK_FALSE(frame({button(EventType::MouseButtonUp, MouseButton::Left), key(EventType::KeyUp, Key::LeftAlt)}));

    const math::vec3 before = camera.position;
    const math::quat turned = camera.rotation;
    CHECK(frame({button(EventType::MouseButtonDown, MouseButton::Middle), move(30, 0)}));
    CHECK(math::dot(camera.position - before, camera.right()) < -0.1f); // the scene follows the mouse
    CHECK(camera.rotation.x == turned.x);
    CHECK_FALSE(frame({button(EventType::MouseButtonUp, MouseButton::Middle)}));

    const float far = math::length(camera.position);
    frame({wheel(2.0f)});
    CHECK(math::length(camera.position) < far * 0.85f);
    for (int i = 0; i < 20; ++i) frame({wheel(-1.0f)});
    CHECK(math::length(camera.position) > far);
}

TEST_CASE("a convex hull wraps the points and leaves out those inside" * doctest::skip(!scene::createPhysics3D())) {
    std::vector<math::vec3> points;
    for (int i = 0; i < 8; ++i) points.push_back({i & 1 ? 3.0f : 1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : -1.0f});
    points.push_back({2.0f, 0.2f, 0.1f}); // inside
    const std::vector<math::vec3> hull = scene::convexHull(points);
    CHECK(hull.size() == 36); // twelve triangles
    for (const math::vec3 p : hull) {
        CHECK(std::abs(std::abs(p.x - 2.0f) - 1.0f) < 0.01f);
        CHECK(std::abs(std::abs(p.y) - 1.0f) < 0.01f);
    }
}
