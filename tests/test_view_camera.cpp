// Turning, sliding and zooming a 3D view (TODO 2.10), and the hull a Convex collider's outline shows. No GPU.
#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>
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

TEST_CASE("view camera: in Blender's style the middle mouse turns it, Shift slides it, and Ctrl or Cmd brings it closer (D-470)") {
    render::Camera camera;
    render::OrbitCameraController orbit;
    orbit.style = render::NavigationStyle::Blender;
    int turns = 0;
    orbit.beforeTurn = [&] { ++turns; };
    platform::InputState input;
    const auto frame = [&](std::initializer_list<platform::Event> events) {
        input.beginFrame();
        for (const platform::Event& e : events) input.handle(e);
        return orbit.update(camera, input, true, [] { return math::vec3{}; });
    };
    const auto down = [](MouseButton b) { return button(EventType::MouseButtonDown, b); };
    const auto up = [](MouseButton b) { return button(EventType::MouseButtonUp, b); };
    const float away = math::length(camera.position);

    math::quat turned = camera.rotation;
    CHECK(frame({down(MouseButton::Middle)}));
    CHECK(turns == 0); // a press alone leaves a flat view flat
    CHECK(frame({move(50, 0)}));
    CHECK(turns == 1);
    CHECK(camera.position.x < -0.5f);
    CHECK(math::length(camera.position) == doctest::Approx(away).epsilon(0.001));
    CHECK(camera.rotation.y != turned.y);
    CHECK_FALSE(frame({up(MouseButton::Middle)}));

    turned = camera.rotation;
    math::vec3 before = camera.position;
    CHECK(frame({key(EventType::KeyDown, Key::LeftShift), down(MouseButton::Middle), move(30, 0)}));
    CHECK(frame({key(EventType::KeyUp, Key::LeftShift), move(30, 0)})); // it stays what it was
    CHECK(math::dot(camera.position - before, camera.right()) < -0.2f);
    CHECK(camera.rotation.y == turned.y);
    frame({up(MouseButton::Middle)});

    for (const Key mod : {Key::LeftCtrl, Key::LeftSuper}) {
        const float far = math::length(camera.position);
        CHECK(frame({key(EventType::KeyDown, mod), down(MouseButton::Middle), move(0, -40)})); // up
        CHECK(math::length(camera.position) < far * 0.9f);
        CHECK(frame({move(0, 90)}));
        CHECK(math::length(camera.position) > far);
        CHECK(camera.rotation.y == turned.y);
        CHECK_FALSE(frame({key(EventType::KeyUp, mod), up(MouseButton::Middle)}));
    }
    before = camera.position;
    CHECK(frame({key(EventType::KeyDown, Key::LeftAlt), down(MouseButton::Left)})); // for a trackpad
    frame({move(40, 0)});
    CHECK(camera.rotation.y != turned.y);
    frame({up(MouseButton::Left), key(EventType::KeyUp, Key::LeftAlt)});

    camera.orthoHeight = 10.0f; // a flat view shows less of the level
    frame({key(EventType::KeyDown, Key::LeftCtrl), down(MouseButton::Middle), move(0, -40)});
    CHECK(camera.orthoHeight < 9.0f);
    frame({key(EventType::KeyUp, Key::LeftCtrl), up(MouseButton::Middle)});
}

TEST_CASE("view camera: a control on the screen turns, slides and zooms while it's held (D-470)") {
    render::Camera camera;
    render::OrbitCameraController orbit;
    platform::InputState input;
    const auto frame = [&](render::ViewDrag held, float dx, float dy) {
        input.beginFrame();
        input.handle(move(dx, dy));
        orbit.held = held;
        return orbit.update(camera, input, false, [] { return math::vec3{}; });
    };
    const math::vec3 start = camera.position;
    CHECK_FALSE(frame(render::ViewDrag::None, 40, 0));
    CHECK(camera.position == start);
    CHECK(frame(render::ViewDrag::Orbit, 40, 0));
    CHECK(math::length(camera.position) == doctest::Approx(math::length(start)).epsilon(0.001));
    CHECK(camera.position.x < -0.5f);
    CHECK_FALSE(frame(render::ViewDrag::None, 40, 0));
    CHECK(frame(render::ViewDrag::Zoom, 0, -40));
    CHECK(math::length(camera.position) < math::length(start) * 0.9f);
}

TEST_CASE("view camera: two fingers on a trackpad turn, slide and zoom in Blender's style, and a pinch zooms in both (D-470)") {
    render::Camera camera;
    render::OrbitCameraController orbit;
    platform::InputState input;
    const auto frame = [&](std::initializer_list<platform::Event> events) {
        input.beginFrame();
        for (const platform::Event& e : events) input.handle(e);
        return orbit.update(camera, input, true, [] { return math::vec3{}; });
    };
    const auto fingers = [](float dx, float dy, bool began = false) {
        platform::Event e = wheel(dy * 0.1f);
        e.trackpad = true;
        e.began = began;
        e.dx = dx;
        e.dy = dy;
        return e;
    };
    platform::Event pinch;
    pinch.type = EventType::Pinch;
    const auto away = [&] { return math::length(camera.position); };

    float before = away();
    frame({fingers(0, 20, true)});
    CHECK(away() < before * 0.9f); // Ayana's: as the wheel
    orbit.style = render::NavigationStyle::Blender;
    before = away();
    math::quat turned = camera.rotation;
    CHECK_FALSE(frame({fingers(30, 10, true)})); // the mouse stays on the screen
    CHECK(camera.rotation.y != turned.y);
    CHECK(away() == doctest::Approx(before).epsilon(0.001));
    frame({key(EventType::KeyDown, Key::LeftShift)}); // what it began goes on, as the movement runs out
    turned = camera.rotation;
    frame({fingers(10, 0)});
    CHECK(camera.rotation.y != turned.y);

    turned = camera.rotation;
    math::vec3 from = camera.position;
    frame({fingers(30, 0, true)});
    CHECK(camera.rotation.y == turned.y);
    CHECK(math::dot(camera.position - from, camera.right()) < -0.1f);
    frame({key(EventType::KeyUp, Key::LeftShift), key(EventType::KeyDown, Key::LeftSuper)});
    before = math::dot(camera.position, camera.forward());
    frame({fingers(0, -40, true)});
    CHECK(math::dot(camera.position, camera.forward()) > before + 0.1f); // up comes closer
    CHECK(camera.rotation.y == turned.y);
    frame({key(EventType::KeyUp, Key::LeftSuper), wheel(-1.0f)}); // a real wheel zooms as ever
    CHECK(camera.rotation.y == turned.y);
    for (const auto style : {render::NavigationStyle::Ayana, render::NavigationStyle::Blender}) {
        orbit.style = style;
        before = math::dot(camera.position, camera.forward());
        pinch.scale = 1.1f;
        frame({pinch, pinch});
        CHECK(math::dot(camera.position, camera.forward()) > before);
    }

    render::Camera2D flat;
    render::Camera2DController pan;
    pan.style = render::NavigationStyle::Blender;
    const auto frame2D = [&](std::initializer_list<platform::Event> events) {
        input.beginFrame();
        for (const platform::Event& e : events) input.handle(e);
        pan.update(flat, input, 0.016f, true, {400, 300}, {800, 600}, 2.0f);
    };
    const float zoom = flat.zoom;
    frame2D({fingers(20, 10, true)});
    CHECK(flat.position.x < 0.0f);
    CHECK(flat.position.y > 0.0f);
    CHECK(flat.zoom == zoom);
    pinch.scale = 1.02f;
    for (int i = 0; i < 20; ++i) frame2D({pinch}); // each too little for one more whole pixel
    CHECK(flat.zoom > zoom * 1.2f);
}

TEST_CASE("2D view: in Blender's style Ctrl and the middle mouse zoom, and without it it pans (D-470)") {
    render::Camera2D camera;
    camera.pixelPerfect = false;
    render::Camera2DController pan;
    platform::InputState input;
    const auto frame = [&](std::initializer_list<platform::Event> events) {
        input.beginFrame();
        for (const platform::Event& e : events) input.handle(e);
        return pan.update(camera, input, 0.016f, true, {100, 100}, {800, 600}, 1.0f);
    };
    const auto zoomDrag = [&] {
        frame({key(EventType::KeyDown, Key::LeftCtrl), button(EventType::MouseButtonDown, MouseButton::Middle), move(0, -50)});
        frame({key(EventType::KeyUp, Key::LeftCtrl), button(EventType::MouseButtonUp, MouseButton::Middle)});
    };
    const float zoom = camera.zoom;
    zoomDrag();
    CHECK(camera.zoom == zoom); // Ayana's: it panned
    CHECK(camera.position.y != 0.0f);
    pan.style = render::NavigationStyle::Blender;
    const math::vec2 at = camera.position;
    zoomDrag();
    CHECK(camera.zoom > zoom * 1.2f);
    CHECK(camera.position == at);
    frame({button(EventType::MouseButtonDown, MouseButton::Middle), move(20, 0)});
    CHECK(camera.position.x < at.x);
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
