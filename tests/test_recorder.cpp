// Time-travel debugging (TODO 4.2, D-284): Play recorded, shown as it was at any kept frame, and put back.
#include <ayana/scene/Components.h>
#include <ayana/scene/Recorder.h>
#include <doctest/doctest.h>

using namespace ayana;
using namespace ayana::scene;

namespace {

// Ten frames: A moves one unit a frame, B stands still, C appears at frame 5, D goes at frame 7.
struct Play {
    Scene s;
    EntityId a = s.create("A"), b = s.create("B"), d = s.create("D");
    Guid ga = s.guid(a), gb = s.guid(b), gd = s.guid(d), gc;
    Recorder rec;
    explicit Play(Recorder::Limits limits = {}) {
        rec.start(s, limits);
        for (int f = 0; f < 10; ++f) {
            s.transform(a).position.x = static_cast<float>(f + 1);
            if (f == 5) gc = s.guid(s.create("C"));
            if (f == 7) s.destroy(s.find(gd));
            rec.record(s, 0.1 * (f + 1));
        }
    }
};

} // namespace

TEST_CASE("recorder: only what changed is kept, and the scene is shown as it was at a frame, then put back") {
    Play p;
    REQUIRE(p.rec.frames() == 10);
    CHECK(p.rec.timeOf(9) == doctest::Approx(1.0));
    CHECK(p.rec.bytes() > 0);

    p.rec.show(p.s, 2); // after the third frame: A at 3, no C yet, D still there
    CHECK(p.rec.showing());
    CHECK(p.s.transform(p.s.find(p.ga)).position.x == doctest::Approx(3.0f));
    CHECK(p.s.find(p.gc) == kNoEntity);
    CHECK(p.s.find(p.gd) != kNoEntity);
    CHECK(p.s.find(p.gb) != kNoEntity);
    p.rec.show(p.s, 6); // scrubbing on: C now, D still
    CHECK(p.s.transform(p.s.find(p.ga)).position.x == doctest::Approx(7.0f));
    CHECK(p.s.find(p.gc) != kNoEntity);
    CHECK(p.s.find(p.gd) != kNoEntity);
    p.rec.record(p.s, 9.0); // nothing is recorded while the past shows
    CHECK(p.rec.frames() == 10);

    p.rec.present(p.s);
    CHECK_FALSE(p.rec.showing());
    CHECK(p.s.transform(p.s.find(p.ga)).position.x == doctest::Approx(10.0f));
    CHECK(p.s.find(p.gc) != kNoEntity);
    CHECK(p.s.find(p.gd) == kNoEntity);
    CHECK(p.s.all().size() == 3);
}

TEST_CASE("recorder: the trail is where the object was, and the oldest frames go past the limits") {
    Play p;
    const std::vector<math::vec3> trail = p.rec.trail(p.ga);
    REQUIRE(trail.size() == 11); // where it started, and each frame
    CHECK(trail.front().x == doctest::Approx(0.0f));
    CHECK(trail.back().x == doctest::Approx(10.0f));
    CHECK(p.rec.trail(p.gb).size() == 1); // it stood still

    Play short_({.seconds = 0.35});
    CHECK(short_.rec.frames() <= 5);
    CHECK(short_.rec.timeOf(0) >= 0.6); // the newest 0.35 s or so
    short_.rec.show(short_.s, 0); // the oldest kept: the folded base underneath is right
    const double t = short_.rec.timeOf(0);
    CHECK(short_.s.transform(short_.s.find(short_.ga)).position.x == doctest::Approx(static_cast<float>(t * 10.0)));
    CHECK(short_.s.find(short_.gc) != kNoEntity);
    short_.rec.present(short_.s);
    CHECK(short_.s.transform(short_.s.find(short_.ga)).position.x == doctest::Approx(10.0f));

    Play tiny({.bytes = 1});
    CHECK(tiny.rec.frames() == 1); // the budget: only the newest stays
}
