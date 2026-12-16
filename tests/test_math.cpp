#include <ayana/math/Math.h>
#include <doctest/doctest.h>

#include <initializer_list>

using namespace ayana::math;

TEST_CASE("vec3 basic operations") {
    const vec3 a{1, 2, 3}, b{4, 5, 6};
    CHECK(a + b == vec3{5, 7, 9});
    CHECK(b - a == vec3{3, 3, 3});
    CHECK(a * 2.0f == vec3{2, 4, 6});
    CHECK(dot(a, b) == doctest::Approx(32.0f));
    CHECK(cross(vec3{1, 0, 0}, vec3{0, 1, 0}) == vec3{0, 0, 1});
    CHECK(length(vec3{3, 4, 0}) == doctest::Approx(5.0f));
    CHECK(nearlyEqual(normalize(vec3{0, 0, 9}), vec3{0, 0, 1}));
    CHECK(normalize(vec3{}) == vec3{}); // zero stays zero, no NaN
    CHECK(lerp(vec3{0}, vec3{10}, 0.25f) == vec3{2.5f});
}

TEST_CASE("vec4 is SIMD friendly") {
    static_assert(alignof(vec4) == 16);
    static_assert(alignof(mat4) == 16);
    static_assert(sizeof(quat) == 16);
    CHECK(vec4(vec3{1, 2, 3}, 4).xyz() == vec3{1, 2, 3});
}

TEST_CASE("mat4 identity and multiplication") {
    const mat4 t = translation({1, 2, 3});
    CHECK(transformPoint(t, {0, 0, 0}) == vec3{1, 2, 3});
    CHECK(transformDir(t, {1, 0, 0}) == vec3{1, 0, 0});
    CHECK(nearlyEqual(t * mat4::identity(), t));
    const mat4 s = scaling({2, 2, 2});
    CHECK(transformPoint(t * s, {1, 1, 1}) == vec3{3, 4, 5}); // scale then translate
    CHECK(nearlyEqual(transpose(transpose(t)), t));
    CHECK(t.at(0, 3) == 1.0f); // row 0, column 3 = translation x
}

TEST_CASE("mat4 inverse") {
    const mat4 m = trs({3, -2, 5}, quat::fromAxisAngle({1, 1, 0}, 0.7f), {2, 3, 0.5f});
    CHECK(nearlyEqual(m * inverse(m), mat4::identity(), 1e-4f));
    CHECK(nearlyEqual(inverse(m) * m, mat4::identity(), 1e-4f));
    mat4 singular = scaling({1, 0, 1});
    CHECK(nearlyEqual(inverse(singular), mat4::identity()));
}

TEST_CASE("quaternion rotation") {
    const quat q = quat::fromAxisAngle({0, 1, 0}, kHalfPi);
    CHECK(nearlyEqual(rotate(q, {1, 0, 0}), vec3{0, 0, -1}));
    CHECK(nearlyEqual(transformDir(rotation(q), {1, 0, 0}), vec3{0, 0, -1}));
    const quat q2 = q * q; // 180 degrees about Y
    CHECK(nearlyEqual(rotate(q2, {1, 0, 0}), vec3{-1, 0, 0}));
    CHECK(nearlyEqual(rotate(conjugate(q), rotate(q, {0.3f, 0.5f, 0.7f})), vec3{0.3f, 0.5f, 0.7f}));
}

TEST_CASE("quaternion slerp") {
    const quat a = quat::identity();
    const quat b = quat::fromAxisAngle({0, 0, 1}, kHalfPi);
    CHECK(nearlyEqualRotation(slerp(a, b, 0.0f), a));
    CHECK(nearlyEqualRotation(slerp(a, b, 1.0f), b));
    CHECK(nearlyEqualRotation(slerp(a, b, 0.5f), quat::fromAxisAngle({0, 0, 1}, kHalfPi * 0.5f)));
    const quat neg{-b.x, -b.y, -b.z, -b.w}; // same rotation, opposite hemisphere
    CHECK(nearlyEqualRotation(slerp(a, neg, 0.5f), quat::fromAxisAngle({0, 0, 1}, kHalfPi * 0.5f)));
}

TEST_CASE("quaternion from basis") {
    for (const quat q : {quat::fromEuler({0.3f, -1.1f, 0.7f}), quat::fromAxisAngle({0, 0, 1}, kPi),
                         quat::fromAxisAngle({1, 0, 0}, kPi * 0.9f), quat::fromAxisAngle({0, 1, 0}, -kPi * 0.95f)}) {
        const quat back = quat::fromBasis(rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1}));
        CHECK(nearlyEqualRotation(back, q, 1e-4f));
    }
}

TEST_CASE("euler round trip") {
    const vec3 e{radians(20.0f), radians(-35.0f), radians(10.0f)};
    const vec3 back = toEuler(quat::fromEuler(e));
    CHECK(nearlyEqual(back, e, 1e-4f));
    CHECK(nearlyEqualRotation(quat::fromEuler({0, kHalfPi, 0}), quat::fromAxisAngle({0, 1, 0}, kHalfPi)));
}

TEST_CASE("euler straight up and down: all the turn is roll") {
    for (const float pitch : {90.0f, -90.0f}) {
        CAPTURE(pitch);
        const vec3 e = toEuler(quat::fromEuler({radians(pitch), 0.0f, radians(40.0f)}));
        CHECK(degrees(e.x) == doctest::Approx(pitch).epsilon(0.0001));
        CHECK(e.y == 0.0f);
        CHECK(degrees(e.z) == doctest::Approx(40.0f).epsilon(0.0001));
        // The same rotation, however it was written.
        const quat q = quat::fromEuler({radians(pitch), radians(25.0f), radians(40.0f)});
        CHECK(nearlyEqualRotation(quat::fromEuler(toEuler(q)), q));
    }
    const vec3 steep{radians(89.5f), radians(30.0f), radians(-70.0f)}; // close, but still apart
    CHECK(nearlyEqual(toEuler(quat::fromEuler(steep)), steep, 1e-3f));
}

TEST_CASE("lookAt puts target on -Z") {
    const mat4 v = lookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    CHECK(nearlyEqual(transformPoint(v, {0, 0, 0}), vec3{0, 0, -5}));
    const mat4 v2 = lookAt({3, 4, 5}, {1, 1, 1}, {0, 1, 0});
    const vec3 p = transformPoint(v2, {1, 1, 1});
    CHECK(p.x == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(p.y == doctest::Approx(0.0f).epsilon(1e-5));
    CHECK(p.z < 0.0f);
}

TEST_CASE("reverse-Z perspective maps near to 1 and far to 0") {
    const mat4 p = perspectiveReverseZ(radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const vec4 n = p * vec4{0, 0, -0.1f, 1};
    const vec4 f = p * vec4{0, 0, -100.0f, 1};
    CHECK(n.z / n.w == doctest::Approx(1.0f));
    CHECK(f.z / f.w == doctest::Approx(0.0f).epsilon(1e-5));
    const vec4 mid = p * vec4{0, 0, -10.0f, 1};
    CHECK(mid.z / mid.w > 0.0f);
    CHECK(mid.z / mid.w < 1.0f);
}

TEST_CASE("reverse-Z orthographic maps the box to clip space") {
    const mat4 p = orthographicReverseZ(-4.0f, 4.0f, -2.0f, 2.0f, -10.0f, 10.0f);
    const vec4 a = p * vec4{-4, -2, 10, 1}; // left-bottom, nearest (z_view = -zNear = 10)
    CHECK(a.x == doctest::Approx(-1.0f));
    CHECK(a.y == doctest::Approx(-1.0f));
    CHECK(a.z == doctest::Approx(1.0f));
    const vec4 b = p * vec4{4, 2, -10, 1}; // right-top, farthest
    CHECK(b.x == doctest::Approx(1.0f));
    CHECK(b.y == doctest::Approx(1.0f));
    CHECK(b.z == doctest::Approx(0.0f).epsilon(1e-6));
    CHECK(nearlyEqual(p * inverse(p), mat4::identity(), 1e-5f));
}
