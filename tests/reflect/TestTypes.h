#pragma once

// Annotated types for test_reflect.cpp. tests/CMakeLists.txt runs the
// reflection generator over this header.

#include <ayana/core/Guid.h>
#include <ayana/ecs/Entity.h>
#include <ayana/math/Math.h>
#include <ayana/reflect/Annotations.h>

#include <string>
#include <vector>

namespace ayana::test {

AYANA_ENUM()
enum class Shape : u8 { Box, Circle = 5, Capsule };

AYANA_ENUM(DisplayName = "Signed Mode")
enum class SignedMode : i16 { Negative = -2, Zero = 0, Positive = 7 };

AYANA_STRUCT()
struct Curve {
    float start = 0.0f;
    float end = 1.0f;
};

/* A struct with { braces } in comments and "strings" must not confuse the parser. */
struct NotReflected {
    AYANA_FIELD() int x = 0; // annotations in unannotated structs are ignored
    void f() { const char* s = "}"; (void)s; }
};

AYANA_COMPONENT(Category = "Test", Icon = "box", DisplayName = "Test Body")
struct TestBody {
    AYANA_FIELD(Min = 0, Max = 100, Step = 0.5f, Tooltip = "Mass in \"kg\"")
    float mass = 1.0f;
    i32 layer = -3;
    u16 flags = 7;
    bool sleeping = false;
    double precise = 2.5;
    std::string label = "body";
    math::vec2 offset{1.0f, 2.0f};
    AYANA_FIELD(Color) math::vec4 tint{1.0f, 0.5f, 0.25f, 1.0f};
    math::vec3 axis = {0.0f, 1.0f, 0.0f};
    math::quat rotation{};
    Shape shape = Shape::Circle;
    SignedMode mode = SignedMode::Negative;
    Guid asset{};
    ecs::Entity target{};
    Curve curve{};
    std::vector<Curve> keys;
    std::vector<i32> ids{1, 2, 3};
    AYANA_IGNORE() int cache = 0;
    AYANA_FIELD(Hidden, Transient) int pixelsPerUnit = 16;

    static constexpr int kMax = 4;
    static int instances;
    using Alias = int;
    float twiceMass() const { return mass * 2.0f; }
    bool heavierThan(const TestBody& other) const { return mass > other.mass; }

    struct Nested {
        int unreflected = 0;
    };
};

AYANA_COMPONENT()
struct TestTag {
    AYANA_STRUCT()
    struct Inner {
        u8 value = 9;
    };
    Inner inner{};
};

// A plain struct, not reflected: used to check validate().
struct Unregistered {
    int x = 0;
};

} // namespace ayana::test
