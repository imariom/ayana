// Cinematic timelines (TODO 5.14, D-365): the file, values between keys, finding objects, playing, and the API.

#include "AnimatedModel.h"

#include <doctest/doctest.h>

#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>
#include <ayana/scene/Animation2D.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Simulation.h>
#include <ayana/scene/Timeline.h>
#include <ayana/scripting/ScriptSystem.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <map>

using namespace ayana;
using namespace ayana::scene;
using Kind = TimelineSystem::Event::Kind;

namespace {
constexpr const char* kIntro = R"(length = 4

track = camera
shot = 0 0 Wide
shot = 2 1 Close Up
shot = 3.5 0

track = field Door : rotation
key = 0 linear 0 0 0
key = 2 linear 0 90 0

track = field Lamp : Light.intensity
key = 1 step 2
key = 3 smooth 5

track = active Ghost
active = 1 on
active = 2.5 off

track = sound voice
sound = 0.5 0.8 Audio/hello.wav

track = event
event = 0 begun
event = 3 door_opened
)";

Timeline parsed(const std::string& text) {
    std::vector<std::string> errors;
    Timeline t = parseTimeline(text, errors);
    for (const std::string& e : errors) FAIL_CHECK(e);
    return t;
}
std::string names(const std::vector<TimelineSystem::Event>& events) {
    std::string out;
    for (const auto& e : events) out += (out.empty() ? "" : ", ") + (e.kind == Kind::Finished ? std::string("finished") : e.name);
    return out;
}
} // namespace

TEST_CASE("Timeline: the file reads, and writes back the same") {
    const Timeline t = parsed(kIntro);
    REQUIRE(t.tracks.size() == 6);
    CHECK(t.tracks[0].items[1].name == "Close Up");
    CHECK(t.tracks[0].items[2].name.empty());
    CHECK(t.tracks[1].object == "Door");
    CHECK(t.tracks[1].width == 3);
    CHECK(t.tracks[4].group == SoundGroup::Voice);
    CHECK(writeTimeline(t) == kIntro);
    CHECK(parsed("track = event\nevent = 7 x\nevent = 2 y\n").seconds() == 7.0f); // no length: its last item

    std::vector<std::string> errors;
    const Timeline bad = parseTimeline("key = 0 linear 1\ntrack = dance\nkey = 1 linear 2\ntrack = field A : scale\nkey = 0 linear 1 1 1\nkey = 1 linear 2\n"
                                       "key = x linear 1 1 1\nlength = long\ntrack = clip B\nclip = 0 0.2 maybe Run\n", errors);
    CHECK(errors.size() == 6);
    REQUIRE(bad.tracks.size() == 2);
    CHECK(bad.tracks[0].items.size() == 1);
}

TEST_CASE("Timeline: values between keys") {
    const auto at = [](const char* ease, float seconds) {
        return timelineValue(parsed(std::format("track = field A : B.c\nkey = 1 {} 10\nkey = 3 {} 20\nkey = 4 linear 60\n", ease, ease)).tracks[0], seconds).x;
    };
    for (const char* ease : {"step", "linear", "smooth", "in", "out", "curve"}) {
        CHECK(at(ease, 0.0f) == 10.0f);
        CHECK(at(ease, 3.0f) == doctest::Approx(20.0f));
        CHECK(at(ease, 9.0f) == 60.0f);
    }
    CHECK(at("step", 2.9f) == 10.0f);
    CHECK(at("linear", 1.5f) == doctest::Approx(12.5f));
    CHECK(at("smooth", 1.5f) < 12.5f);
    CHECK(at("smooth", 2.0f) == doctest::Approx(15.0f));
    CHECK(at("in", 2.0f) == doctest::Approx(12.5f));
    CHECK(at("out", 2.0f) == doctest::Approx(17.5f));
    // A curve goes through a key without stopping: as fast before it as after.
    const float before = at("curve", 3.0f) - at("curve", 2.99f), after = at("curve", 3.01f) - at("curve", 3.0f);
    CHECK(before == doctest::Approx(after).epsilon(0.05));
    CHECK(before > 0.05f);
}

TEST_CASE("Timeline: objects by name, its own ones first") {
    Scene s;
    const EntityId other = s.create("Door"), handleElsewhere = s.create("Handle"), show = s.create("Show"), door = s.create("Door"), handle = s.create("Handle");
    s.setParent(door, show);
    s.setParent(handle, door);
    CHECK(timelineObject(s, show, "Door") == door);
    CHECK(timelineObject(s, other, "Door") == other);
    CHECK(timelineObject(s, other, "Handle") == handleElsewhere);
    CHECK(timelineObject(s, other, "Door/Handle") == handle);
    CHECK(timelineObject(s, show, ".") == show);
    CHECK(timelineObject(s, show, "Window") == kNoEntity);

    s.set<Light>(door);
    const auto fields = timelineFields(s, door);
    CHECK(std::ranges::find(fields, "position") != fields.end());
    CHECK(std::ranges::find(fields, "Light.intensity") != fields.end());
    CHECK(std::ranges::find(fields, "Light.enabled") != fields.end());
}

TEST_CASE("Timeline: plays cameras, fields, objects and events, and gives the camera back") {
    Scene s;
    const auto camera = [&](const char* name, float x, float fov, bool on) {
        const EntityId e = s.create(name);
        s.transform(e).position = {x, 0, 0};
        CameraComponent c;
        c.fovYDegrees = fov;
        c.enabled = on;
        s.set<CameraComponent>(e, c);
        return e;
    };
    const EntityId game = camera("Main Camera", 100, 60, true), wide = camera("Wide", 0, 80, false), close = camera("Close Up", 10, 40, false);
    const EntityId door = s.create("Door"), lamp = s.create("Lamp"), ghost = s.create("Ghost"), show = s.create("Show");
    s.set<Light>(lamp);
    s.info(ghost).active = false;
    s.set<TimelinePlayer>(show, {.timeline = "Intro.timeline"});
    TimelineSystem system;
    system.setLoader([](const std::string& path) { return path == "Intro.timeline" ? std::optional<std::string>(kIntro) : std::nullopt; });
    const auto x = [&] {
        render::Camera c;
        REQUIRE(s.applyMainCamera(c));
        return c.position.x;
    };
    const TimelinePlayer& p = *s.get<TimelinePlayer>(show);
    CHECK(s.mainCamera() == game);
    int moved = 0;
    CHECK(names(system.update(s, 0.25f, [&](EntityId e) { moved += e == door; })) == "begun"); // the first frame shows its start
    CHECK(moved == 1);
    CHECK(p.time == 0.0f);
    CHECK(s.mainCamera() == wide);
    CHECK(x() == 0.0f);
    CHECK_FALSE(s.info(ghost).active);
    CHECK(s.get<Light>(lamp)->intensity == 2.0f);
    CHECK(names(system.update(s, 0.5f)) == "Audio/hello.wav");
    CHECK(names(system.update(s, 0.5f)) == "");
    CHECK(math::degrees(math::toEuler(s.transform(door).rotation).y) == doctest::Approx(45.0f));
    CHECK(s.info(ghost).active);
    system.update(s, 1.5f); // 2.5 s: halfway to the close-up
    CHECK(s.mainCamera() == close);
    CHECK(x() == doctest::Approx(5.0f));
    render::Camera c;
    s.applyMainCamera(c);
    CHECK(math::degrees(c.fovY) == doctest::Approx(60.0f));
    CHECK_FALSE(s.info(ghost).active);
    CHECK(names(system.update(s, 0.7f)) == "door_opened");
    CHECK(x() == doctest::Approx(10.0f));
    CHECK(s.get<Light>(lamp)->intensity == 5.0f);
    system.update(s, 0.4f); // 3.6 s: no name is the game's own camera
    CHECK(s.mainCamera() == game);
    CHECK(names(system.update(s, 5.0f)) == "finished");
    CHECK_FALSE(p.playing);
    CHECK_FALSE(s.cameraEffects().shot.on);
    CHECK(names(system.update(s, 5.0f)) == ""); // it doesn't start again

    // Skipped: how things end, and the events, not the sounds.
    system.play(*s.get<TimelinePlayer>(show));
    system.update(s, 0.1f);
    CHECK(names(system.finish(s, show)) == "door_opened, finished");
    CHECK(math::degrees(math::toEuler(s.transform(door).rotation).y) == doctest::Approx(90.0f));
    CHECK_FALSE(s.info(ghost).active);
    CHECK(s.mainCamera() == game);

    // Again and again, with what's on either side of the end.
    s.get<TimelinePlayer>(show)->loop = true;
    system.play(*s.get<TimelinePlayer>(show), 3.9f);
    CHECK(names(system.update(s, 0.1f)) == "");
    CHECK(names(system.update(s, 0.7f)) == "begun, Audio/hello.wav");
    CHECK(p.time == doctest::Approx(0.6f));
    system.update(s, 0.1f);
    REQUIRE(s.mainCamera() == wide);
    s.destroy(show); // gone while it has the camera
    system.update(s, 0.1f);
    CHECK(s.mainCamera() == game);
}

TEST_CASE("Timeline: 2D cameras blend too") {
    Scene s;
    const auto camera = [&](const char* name, float x, float height) {
        const EntityId e = s.create(name);
        s.transform(e).position = {x, 0, 0};
        CameraComponent c;
        c.mode = CameraComponent::Mode::Orthographic2D;
        c.viewHeight = height;
        s.set<CameraComponent>(e, c);
        return e;
    };
    camera("Main Camera", 0, 5);
    const EntityId near = camera("Near", 8, 20);
    s.cameraEffects().shot = {.to = near, .part = 0.5f, .on = true};
    render::Camera2D c;
    REQUIRE(s.mainCamera2D(c, 200.0f));
    CHECK(c.position.x == doctest::Approx(4.0f));
    CHECK(c.zoom == doctest::Approx(20.0f)); // between 40 and 10
}

TEST_CASE("Timeline: animations show the moment they're at, fade, and give the animator back") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "ayana_timeline_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    writeAnimatedModel(dir / "column.gltf"); // Slide moves its hat by (2, 0, 0) in 2 seconds; Bend turns it
    assets::AssetDatabase db;
    db.open(dir);
    Scene s;
    const EntityId column = s.create("Column"), show = s.create("Show");
    MeshRenderer mesh;
    mesh.model = "column.gltf";
    s.set<MeshRenderer>(column, mesh);
    s.set<Animator3D>(column, {.clip = "Bend"});
    AnimatorSystem3D animators;
    animators.setAssets(&db);
    TimelineSystem timelines;
    const Timeline t = parsed("length = 5\ntrack = clip Column\nclip = 1 0 once Slide\nclip = 3.5 1 loop\n");
    const auto hat = [&](float seconds, float dt) {
        timelines.show(s, show, t, seconds);
        animators.update(s, dt);
        const Animator3D& a = *s.get<Animator3D>(column);
        return a.nodes[static_cast<usize>(animators.rig("column.gltf")->node("Hat"))].cols[3].xyz();
    };
    CHECK(hat(0.0f, 0.0f).y == doctest::Approx(3.0f)); // its own, at its start
    const math::vec3 own = hat(0.5f, 0.5f);
    CHECK(own.y < 2.9f);
    const math::vec3 one = hat(2.0f, 0.5f), two = hat(3.2f, 0.5f);
    CHECK(two.x == doctest::Approx(2.0f)); // once: it stays at its end
    CHECK(two.y == doctest::Approx(3.0f));
    CHECK(hat(2.0f, 0.5f).x == doctest::Approx(one.x)); // where it is in time says all, whatever came before
    const math::vec3 back = hat(4.6f, 0.0f);            // its own waited meanwhile
    CHECK(back.x == doctest::Approx(own.x));
    CHECK(back.y == doctest::Approx(own.y));
    std::filesystem::remove_all(dir);

    // In 2D, a state of the animator.
    const EntityId hero = s.create("Hero");
    s.set<SpriteRenderer>(hero);
    s.set<Animator2D>(hero, {.animator = "hero.animator"});
    AnimatorSystem2D animators2([](const std::string& path) -> std::optional<std::string> {
        if (path == "hero.animator") return "state = Idle 1 idle.anim\nstate = Run 1 run.anim\nstart = Idle\ntransition = Run -> Idle : end\n";
        return path == "idle.anim" ? "grid = 8 1\nframes = 0\nfps = 1\n" : "grid = 8 1\nframes = 4-7\nfps = 2\nloop = false\n";
    });
    const Timeline u = parsed("track = clip Hero\nclip = 1 0 loop Run\nclip = 9 0 loop\n");
    const auto frame = [&](float seconds) {
        timelines.show(s, show, u, seconds);
        animators2.update(s, 0.1f);
        return s.get<SpriteRenderer>(hero)->firstFrame;
    };
    CHECK(frame(0.0f) == 0);
    CHECK(frame(1.6f) == 5);
    CHECK(frame(8.0f) == 7); // the transition at its end waits
    CHECK(frame(1.1f) == 4);
    CHECK(frame(9.0f) == 4);
    CHECK(s.get<Animator2D>(hero)->state == "Run");
}

TEST_CASE("Timeline: from scripts") {
    Scene s;
    const EntityId show = s.create("Show"), door = s.create("Door"), other = s.create("Other");
    s.set<TimelinePlayer>(show, {.timeline = "Intro.timeline", .playOnStart = false});
    const std::map<std::string, std::string> files{{"Intro.timeline", "length = 1\ntrack = field Door : position\nkey = 0 linear 0 0 0\nkey = 1 linear 0 10 0\n"
                                                                     "track = event\nevent = 0.5 half\n"}};
    scripting::ScriptSystem scripts;
    scripts.init(s, nullptr, nullptr, [&](const std::string& p) { return files.contains(p) ? std::optional(files.at(p)) : std::nullopt; });
    scripts.startScripts();
    const auto run = [&](const char* code) {
        const auto r = scripts.execute(code);
        return r.ok ? std::string() : r.text;
    };
    CHECK(run(R"(
        show = scene.find("Show")
        heard = ""
        events.on("half", function(who) heard = heard .. "half " .. who.name .. "; " end)
        events.on("timeline_finished", function(who) heard = heard .. "end " .. who.name .. "; " end)
        show:play_timeline()
    )") == "");
    scene::Simulation none;
    const auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) scripts.runFrame(0.1f, none);
    };
    frames(5); // the first shows its start
    CHECK(s.transform(door).position.y == doctest::Approx(4.0f));
    CHECK(run("assert(show:timeline_playing()); assert(math.abs(show:timeline_time() - 0.4) < 0.01); show:stop_timeline(); assert(not show:timeline_playing())") == "");
    frames(3);
    CHECK(s.transform(door).position.y == doctest::Approx(4.0f));
    CHECK(run("show:play_timeline(0.3) show:finish_timeline()") == "");
    CHECK(run("assert(heard == 'half Show; end Show; ', heard)") == "");
    CHECK(s.transform(door).position.y == doctest::Approx(10.0f));
    CHECK_FALSE(scripts.execute("scene.find('Other'):play_timeline()").ok);
    (void)other;
    scripts.shutdown();
}

TEST_CASE("Timeline: cost" * doctest::skip()) {
    Scene s;
    const EntityId show = s.create("Show");
    std::string text = "length = 1000\n";
    for (int i = 0; i < 100; ++i) {
        s.create(std::format("Thing {}", i));
        text += std::format("track = field Thing {} : position\n", i);
        for (int k = 0; k < 20; ++k) text += std::format("key = {} curve {} 0 0\n", k * 50, k);
    }
    for (int i = 0; i < 5000; ++i) s.create(std::format("Rock {}", i));
    s.set<TimelinePlayer>(show, {.timeline = "a"});
    TimelineSystem system;
    system.setLoader([&](const std::string&) { return std::optional(text); });
    system.update(s, 0.0f);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) system.update(s, 1.0f / 60.0f);
    MESSAGE("100 tracks among 5100 objects: ", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200.0, " ms a frame");
}
