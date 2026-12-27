// Sprite mesh deformation (TODO 4.24, D-299): a mesh from a picture's outline covers it and nothing between its parts;
// weights follow the nearest bones and paint; clips' bone tracks read and write as text; a clip, faded or turned by a
// script, bends the points as the bones move. No GPU.
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SpriteSkin.h>
#include <doctest/doctest.h>

#include <cmath>
#include <span>
#include <unordered_map>

using namespace ayana;
using math::vec2;

namespace {

// Whether a point is inside one of the mesh's triangles (or on its edge).
bool covered(const scene::SpriteMeshShape& m, vec2 p) {
    for (usize t = 0; t + 2 < m.triangles.size(); t += 3) {
        const vec2 a = m.points[static_cast<usize>(m.triangles[t])], b = m.points[static_cast<usize>(m.triangles[t + 1])],
                   c = m.points[static_cast<usize>(m.triangles[t + 2])];
        const auto side = [&](vec2 u, vec2 v) { return (v.x - u.x) * (p.y - u.y) - (v.y - u.y) * (p.x - u.x); };
        if (side(a, b) >= -1e-5f && side(b, c) >= -1e-5f && side(c, a) >= -1e-5f) return true;
    }
    return false;
}

// A picture's pixel (x, y), from the top left, as a point in the sprite's units: one unit a pixel, from the middle.
vec2 pixel(i32 x, i32 y, i32 w, i32 h) { return {static_cast<float>(x) + 0.5f - static_cast<float>(w) * 0.5f, static_cast<float>(h) * 0.5f - static_cast<float>(y) - 0.5f}; }

scene::SpriteSkin arm() { // a stick 4 units tall, with two bones up it
    scene::SpriteSkin skin;
    skin.bones = {{"Upper", -1, {0.0f, -2.0f}, 90.0f, 2.0f}, {"Lower", 0, {0.0f, 0.0f}, 90.0f, 2.0f}};
    for (i32 y = -2; y <= 2; ++y) skin.points.push_back({0.0f, static_cast<float>(y)}), skin.points.push_back({0.5f, static_cast<float>(y)});
    for (i32 k = 0; k < 4; ++k) {
        const i32 a = 2 * k;
        skin.triangles.insert(skin.triangles.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
    }
    scene::autoWeights(skin);
    return skin;
}

} // namespace

TEST_CASE("sprite skin: the mesh covers every opaque pixel, and only the picture") {
    // Two discs side by side, 40 pixels across, 16 apart.
    const i32 w = 112, h = 48;
    std::vector<u8> alpha(static_cast<usize>(w * h), 0);
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x)
            for (const float cx : {24.0f, 88.0f}) {
                const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - 24.0f;
                if (dx * dx + dy * dy < 20.0f * 20.0f) alpha[static_cast<usize>(y * w + x)] = 255;
            }
    const scene::SpriteMeshShape m = scene::spriteMeshFromAlpha(alpha, w, h, {static_cast<float>(w), static_cast<float>(h)}, 6.0f, 0.1f);
    REQUIRE(m.points.size() > 20);
    REQUIRE(m.triangles.size() % 3 == 0);
    CHECK(m.triangles.size() / 3 < 600); // not one a pixel
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x)
            if (alpha[static_cast<usize>(y * w + x)]) REQUIRE_MESSAGE(covered(m, pixel(x, y, w, h)), "pixel " << x << ", " << y);
    // Nothing in the gap between them, nor in the corners.
    for (i32 y = 0; y < h; ++y) CHECK_FALSE(covered(m, pixel(56, y, w, h)));
    CHECK_FALSE(covered(m, pixel(1, 1, w, h)));
    CHECK_FALSE(covered(m, pixel(w - 2, h - 2, w, h)));
    // Every triangle is counter-clockwise, with +Y up.
    for (usize t = 0; t < m.triangles.size(); t += 3) {
        const vec2 a = m.points[static_cast<usize>(m.triangles[t])], b = m.points[static_cast<usize>(m.triangles[t + 1])],
                   c = m.points[static_cast<usize>(m.triangles[t + 2])];
        CHECK((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) > 0.0f);
    }
    // And nothing at all from a clear picture.
    const std::vector<u8> clear(64, 0);
    CHECK(scene::spriteMeshFromAlpha(clear, 8, 8, {1, 1}, 4.0f, 0.1f).points.empty());
}

TEST_CASE("sprite skin: weights follow the nearest bones, add up to 1, and paint") {
    scene::SpriteSkin skin = arm();
    REQUIRE(skin.weights.size() == skin.points.size() * 4);
    for (usize i = 0; i < skin.points.size(); ++i) {
        float total = 0.0f;
        for (usize k = 0; k < 4; ++k) total += skin.weights[i * 4 + k];
        CHECK(total == doctest::Approx(1.0f));
    }
    CHECK(scene::pointWeight(skin, 0, 0) > 0.9f); // the bottom, on Upper
    CHECK(scene::pointWeight(skin, 8, 1) > 0.9f); // the top, on Lower
    CHECK(scene::pointWeight(skin, 4, 0) == doctest::Approx(0.5f).epsilon(0.05)); // the elbow, between

    // Painting Lower onto the bottom.
    CHECK(scene::paintWeight(skin, {0.0f, -2.0f}, 0.6f, 1, 1.0f));
    CHECK(scene::pointWeight(skin, 0, 1) == doctest::Approx(1.0f));
    CHECK(scene::pointWeight(skin, 0, 0) == doctest::Approx(0.0f));
    CHECK(scene::pointWeight(skin, 8, 1) > 0.9f); // out of reach: as it was
    // Taking it away gives the rest back to the other bone.
    CHECK(scene::paintWeight(skin, {0.0f, -2.0f}, 0.6f, 1, -1.0f));
    CHECK(scene::pointWeight(skin, 0, 0) == doctest::Approx(1.0f));

    // Removing Upper takes Lower with it (it hangs from it); removing Lower alone leaves Upper all of it.
    scene::SpriteSkin two = arm();
    scene::removeBone(two, 1);
    REQUIRE(two.bones.size() == 1);
    for (usize i = 0; i < two.points.size(); ++i) CHECK(scene::pointWeight(two, i, 0) == doctest::Approx(1.0f));
    scene::SpriteSkin none = arm();
    scene::removeBone(none, 0);
    CHECK(none.bones.empty());
}

TEST_CASE("sprite skin: bone tracks in clips read and write as text") {
    std::vector<std::string> errors;
    const scene::AnimationClip2D c = scene::parseClip("fps = 10\nloop = true\nturn = Lower : 0 0, 0.5 45, 1 0\nmove = Upper : 0 0 0, 1 0 0.25\n"
                                                      "stretch = Upper : 0 1 1, 0.5 1.1 0.9\nevent = 5 wave\n",
                                                      errors);
    REQUIRE(errors.empty());
    CHECK_FALSE(c.pictures);
    REQUIRE(c.bones.size() == 3);
    CHECK(c.bones[0].bone == "Lower");
    CHECK(c.bones[0].keys.size() == 3);
    CHECK(c.bones[0].keys[1].value.x == doctest::Approx(45.0f));
    CHECK(c.bones[1].keys[1].value.y == doctest::Approx(0.25f));
    CHECK(c.length() == doctest::Approx(1.0f));
    CHECK(c.steps() == 10);
    const scene::AnimationClip2D again = scene::parseClip(scene::writeClip(c), errors);
    CHECK(errors.empty());
    CHECK(again == c);
    // With frames too, it shows them.
    CHECK(scene::parseClip("grid = 2 1\nframes = 0-1\nturn = Arm : 0 0, 1 10\n", errors).pictures);
    // Keys out of order, or with too few numbers, are errors naming the line.
    (void)scene::parseClip("turn = Arm : 0 0, 0 10\nmove = Arm : 0 1\nturn = 0 1\n", errors);
    CHECK(errors.size() == 3);
}

TEST_CASE("sprite skin: a clip bends the points with its bones, fades, and scripts turn them") {
    scene::SpriteSkin skin = arm();
    std::vector<std::string> errors;
    const scene::AnimationClip2D bend = scene::parseClip("loop = false\nturn = Lower : 0 0, 1 90\n", errors);
    const scene::AnimationClip2D still = scene::parseClip("turn = Upper : 0 0, 1 0\n", errors);
    REQUIRE(errors.empty());
    std::vector<vec2> now;
    scene::skinnedPoints(skin, now);
    CHECK(now[9].x == doctest::Approx(0.5f)); // at rest: where they are
    // At the end, Lower has turned 90 degrees left about the elbow: the top (0, 2) goes to (-2, 0).
    scene::poseSpriteSkin(skin, &bend, 1.0f);
    REQUIRE(skin.pose.size() == 2);
    scene::skinnedPoints(skin, now);
    CHECK(now[0].x == doctest::Approx(0.0f).epsilon(1e-4)); // the bottom stays
    CHECK(now[0].y == doctest::Approx(-2.0f));
    CHECK(now[8].x == doctest::Approx(-2.0f).epsilon(0.02));
    CHECK(now[8].y == doctest::Approx(0.0f).epsilon(0.02));
    // Halfway in: 45 degrees.
    scene::poseSpriteSkin(skin, &bend, 0.5f);
    scene::skinnedPoints(skin, now);
    CHECK(now[8].x == doctest::Approx(-2.0f * std::sin(math::kPi / 4.0f)).epsilon(0.02));
    // Fading from a still clip, a quarter of the way: a quarter of the 90 degrees.
    scene::poseSpriteSkin(skin, &bend, 1.0f, &still, 0.0f, 0.25f);
    scene::skinnedPoints(skin, now);
    CHECK(now[8].x == doctest::Approx(-2.0f * std::sin(math::kPi / 8.0f)).epsilon(0.03));
    // A script's turn, on top: Upper 90 degrees right swings the whole arm, at rest otherwise.
    skin.turns = {{"Upper", -90.0f}};
    scene::poseSpriteSkin(skin, nullptr, 0.0f);
    scene::skinnedPoints(skin, now);
    CHECK(now[8].x == doctest::Approx(4.0f).epsilon(0.02)); // (0, 2), 4 above the shoulder at (0, -2), now 4 to its right
    CHECK(now[8].y == doctest::Approx(-2.0f).epsilon(0.02));
    // All the way round, not the short way: halfway in, it's upside down.
    skin.turns.clear();
    const scene::AnimationClip2D spin = scene::parseClip("loop = false\nturn = Upper : 0 0, 1 360\n", errors);
    scene::poseSpriteSkin(skin, &spin, 0.5f);
    scene::skinnedPoints(skin, now);
    CHECK(now[8].y == doctest::Approx(-6.0f).epsilon(0.01));
}

TEST_CASE("sprite skin: an Animator 2D plays its clips on the bones, and leaves the picture alone") {
    scene::Scene s;
    const scene::EntityId e = s.create("Arm");
    scene::SpriteRenderer sprite;
    sprite.texture = "Sprites/arm.png";
    sprite.firstFrame = 3;
    s.set<scene::SpriteRenderer>(e, sprite);
    s.set<scene::SpriteSkin>(e, arm());
    scene::Animator2D a;
    a.animator = "Animations/arm.animator";
    s.set<scene::Animator2D>(e, a);
    const std::unordered_map<std::string, std::string> files{
        {"Animations/arm.animator", "param = up bool 0\nstate = Rest 1 Animations/rest.anim\nstate = Wave 1 Animations/wave.anim\nstart = Rest\n"
                                    "transition = Rest -> Wave : up\n"},
        {"Animations/rest.anim", "turn = Lower : 0 0, 1 0\n"},
        {"Animations/wave.anim", "loop = false\nturn = Lower : 0 90, 1 90\n"},
    };
    scene::AnimatorSystem2D animators([&](const std::string& p) -> std::optional<std::string> {
        const auto it = files.find(p);
        return it == files.end() ? std::nullopt : std::optional<std::string>(it->second);
    });
    animators.update(s, 0.1f);
    std::vector<vec2> now;
    scene::skinnedPoints(*s.get<scene::SpriteSkin>(e), now);
    CHECK(now[8].x == doctest::Approx(0.0f).epsilon(1e-3)); // resting
    CHECK(s.get<scene::SpriteRenderer>(e)->firstFrame == 3); // its picture as it was
    std::string error;
    REQUIRE(animators.setParam(s, e, "up", 1.0f, scene::AnimatorController2D::Param::Type::Bool, error));
    animators.update(s, 0.01f);
    CHECK(animators.state(s, e) == "Wave");
    scene::skinnedPoints(*s.get<scene::SpriteSkin>(e), now);
    const float early = -now[8].x; // fading in: a little of the way
    CHECK(early > 0.0f);
    CHECK(early < 1.0f);
    for (int k = 0; k < 30; ++k) animators.update(s, 0.01f); // past the fade
    scene::skinnedPoints(*s.get<scene::SpriteSkin>(e), now);
    CHECK(now[8].x == doctest::Approx(-2.0f).epsilon(0.02));
}

namespace {
// Where a bone's end is now, with an aim over its rest.
vec2 endAfter(scene::SpriteSkin& skin, usize bone, const scene::SkinAim& aim) {
    scene::poseSpriteSkin(skin, nullptr, 0.0f, nullptr, 0.0f, 1.0f, std::span(&aim, 1));
    vec2 start, end;
    scene::bonePlace(skin, bone, start, end);
    return end;
}
scene::SpriteSkin tail(i32 bones) { // to the right, a unit each
    scene::SpriteSkin skin;
    for (i32 i = 0; i < bones; ++i) skin.bones.push_back({std::string(1, static_cast<char>('A' + i)), i - 1, {static_cast<float>(i), 0.0f}, 0.0f, 1.0f});
    return skin;
}
} // namespace

TEST_CASE("sprite skin: two bones reach a point, and bend to the side they're told") {
    scene::SpriteSkin skin = arm(); // the shoulder at (0, -2), two bones of 2 units, straight up
    for (const vec2 p : {vec2{1.5f, 0.0f}, vec2{-2.0f, -3.0f}, vec2{0.1f, -1.9f}, vec2{0.0f, -4.5f}})
        for (const scene::SpriteBend bend : {scene::SpriteBend::Left, scene::SpriteBend::Right}) {
            const vec2 end = endAfter(skin, 1, {.bone = 1, .point = p, .bend = bend});
            CHECK(math::length(end - p) < 1e-3f);
            vec2 elbow, unused;
            scene::bonePlace(skin, 1, elbow, unused);
            const vec2 to = p - vec2{0.0f, -2.0f}, out = elbow - vec2{0.0f, -2.0f};
            CHECK(math::length(out) == doctest::Approx(2.0f)); // no bone gets longer
            CHECK((to.x * out.y - to.y * out.x > 0.0f) == (bend == scene::SpriteBend::Left));
        }
    // Too far: straight at it, as far as it goes.
    vec2 end = endAfter(skin, 1, {.bone = 1, .point = {10.0f, -2.0f}});
    CHECK(end.x == doctest::Approx(4.0f));
    CHECK(end.y == doctest::Approx(-2.0f).epsilon(1e-3));
    // A pole takes the elbow to its side.
    (void)endAfter(skin, 1, {.bone = 1, .point = {2.0f, -2.0f}, .pole = vec2{1.0f, -5.0f}});
    vec2 elbow, unused;
    scene::bonePlace(skin, 1, elbow, unused);
    CHECK(elbow.y < -2.5f);
    // As posed: the way its clip bends it, whichever that is.
    for (const float bent : {60.0f, -60.0f}) {
        skin.turns = {{"Lower", bent}};
        CHECK(math::length(endAfter(skin, 1, {.bone = 1, .point = {0.0f, 1.0f}}) - vec2{0.0f, 1.0f}) < 1e-3f);
        scene::bonePlace(skin, 1, elbow, unused);
        CHECK((elbow.x > 0.0f) == (bent > 0.0f)); // turned left at the elbow: the elbow is on the right
    }
    skin.turns.clear();
    // Half of it shows, and none of it.
    CHECK(math::length(endAfter(skin, 1, {.bone = 1, .point = {2.0f, -2.0f}, .weight = 0.0f}) - vec2{0.0f, 2.0f}) < 1e-3f);
    end = endAfter(skin, 1, {.bone = 1, .point = {2.0f, -2.0f}, .bend = scene::SpriteBend::Left, .weight = 0.5f});
    CHECK(end.x > 0.2f);
    CHECK(end.y > -1.5f);
    // The mesh goes along: its top corner is where the bone's end is.
    (void)endAfter(skin, 1, {.bone = 1, .point = {1.5f, 0.0f}, .bend = scene::SpriteBend::Left});
    std::vector<vec2> now;
    scene::skinnedPoints(skin, now);
    CHECK(math::length(now[8] - vec2{1.5f, 0.0f}) < 0.1f);
}

TEST_CASE("sprite skin: one bone points at a place, a tail curls to it, and nothing breaks on odd places") {
    scene::SpriteSkin one = tail(1);
    CHECK(math::length(endAfter(one, 0, {.bone = 0, .point = {0.0f, 5.0f}, .bones = 1}) - vec2{0.0f, 1.0f}) < 1e-4f);
    // Looking, by no more than its limit.
    const vec2 end = endAfter(one, 0, {.bone = 0, .point = {0.0f, 5.0f}, .look = true, .limit = math::radians(30.0f)});
    CHECK(std::atan2(end.y, end.x) == doctest::Approx(math::radians(30.0f)));
    scene::SpriteSkin six = tail(6);
    for (const vec2 p : {vec2{2.0f, 3.0f}, vec2{-3.0f, 0.0f}, vec2{4.0f, 0.0f}, vec2{0.5f, -1.0f}}) {
        CHECK(math::length(endAfter(six, 5, {.bone = 5, .point = p, .bones = 6}) - p) < 0.02f);
        for (usize b = 0; b < 6; ++b) {
            vec2 s, e;
            scene::bonePlace(six, b, s, e);
            CHECK(math::length(e - s) == doctest::Approx(1.0f));
        }
    }
    CHECK(math::length(endAfter(six, 5, {.bone = 5, .point = {0.0f, 20.0f}, .bones = 6}) - vec2{0.0f, 6.0f}) < 1e-3f);
    // More bones asked for than there are, its own start, itself as a target, and a place that isn't one.
    CHECK(math::length(endAfter(six, 2, {.bone = 2, .point = {1.0f, 1.0f}, .bones = 99}) - vec2{1.0f, 1.0f}) < 0.02f);
    for (const vec2 p : {vec2{0.0f, 0.0f}, vec2{std::nanf(""), 1.0f}, vec2{INFINITY, 1.0f}}) {
        const vec2 e = endAfter(six, 1, {.bone = 1, .point = p});
        CHECK(std::isfinite(e.x));
        CHECK(std::isfinite(e.y));
    }
    CHECK(math::length(endAfter(six, 3, {.bone = 3, .toBone = 5}) - vec2{4.0f, 0.0f}) < 1e-4f); // it hangs from it: left alone
}

TEST_CASE("sprite skin: in a scene, bones reach for objects and for what scripts say, on a sprite that's moved, turned and mirrored") {
    scene::Scene s;
    const scene::EntityId e = s.create("Arm"), ball = s.create("Ball");
    for (const bool flip : {false, true}) {
        scene::SpriteRenderer sprite;
        sprite.flipX = flip;
        s.set<scene::SpriteRenderer>(e, sprite);
        scene::SpriteSkin skin = arm();
        skin.reaches.push_back({.bone = "Lower", .target = ball});
        s.set<scene::SpriteSkin>(e, skin);
        s.transform(e).position = {10.0f, 5.0f, 0.0f};
        s.transform(e).rotation = math::quat::fromAxisAngle({0, 0, 1}, math::radians(30.0f));
        s.transform(e).scale = {2.0f, 2.0f, 1.0f};
        s.transform(ball).position = {12.0f, 4.0f, 3.0f};
        scene::AnimatorSystem2D animators;
        const auto hand = [&] {
            vec2 start, end;
            scene::bonePlace(*s.get<scene::SpriteSkin>(e), 1, start, end);
            return scene::skinPlace(s, e, nullptr).toWorld(end);
        };
        animators.update(s, 0.1f);
        CHECK(math::length(hand() - vec2{12.0f, 4.0f}) < 1e-3f);
        // A script's own, for one frame, after the list.
        s.get<scene::SpriteSkin>(e)->aims.push_back({.bone = "Lower", .point = {9.0f, 3.0f}});
        animators.update(s, 0.1f);
        CHECK(math::length(hand() - vec2{9.0f, 3.0f}) < 1e-3f);
        animators.update(s, 0.1f);
        CHECK(math::length(hand() - vec2{12.0f, 4.0f}) < 1e-3f);
        // Without its target it rests.
        s.get<scene::SpriteSkin>(e)->reaches[0].target = scene::kNoEntity;
        animators.update(s, 0.1f);
        CHECK(s.get<scene::SpriteSkin>(e)->pose.empty());
    }
}
