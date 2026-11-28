#include "reflect/TestTypes.h"

#include <ayana/ecs/World.h>
#include <ayana/generated/reflect_test_types.h>
#include <ayana/reflect/Registry.h>
#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::reflect;
using ayana::test::Curve;
using ayana::test::Shape;
using ayana::test::SignedMode;
using ayana::test::TestBody;
using ayana::test::TestTag;

// Print Kind values by name in failed CHECKs.
template <>
struct doctest::StringMaker<Kind> {
    static doctest::String convert(Kind k) { return kindName(k); }
};

namespace {

Registry& testRegistry() {
    static Registry r;
    generated::register_test_types(r);
    return r;
}

std::vector<std::string> fieldNames(const TypeInfo& t) {
    std::vector<std::string> out;
    for (const FieldInfo& f : t.fields) out.emplace_back(f.name);
    return out;
}

} // namespace

TEST_CASE("reflect: registered types, names and order") {
    Registry& r = testRegistry();
    CHECK(r.validate().empty());

    const TypeInfo* body = r.get<TestBody>();
    REQUIRE(body != nullptr);
    CHECK(body->name == "TestBody");
    CHECK(body->qualifiedName == "ayana::test::TestBody");
    CHECK(body->displayName == "Test Body");
    CHECK(r.find("TestBody") == body);
    CHECK(r.find("ayana::test::TestBody") == body);
    CHECK(body->size == sizeof(TestBody));
    CHECK(body->align == alignof(TestBody));
    CHECK(body->attributes.text("Category") == "Test");
    CHECK(body->attributes.text("Icon") == "box");

    // Declaration order; ignored, static and function members are left out.
    CHECK(fieldNames(*body) == std::vector<std::string>{"mass", "layer", "flags", "sleeping", "precise", "label",
                                                        "offset", "tint", "axis", "rotation", "shape", "mode",
                                                        "asset", "target", "curve", "keys", "ids", "pixelsPerUnit"});

    CHECK(r.find("Curve") != nullptr);
    CHECK(r.find("ayana::test::TestTag::Inner") != nullptr); // nested reflected struct
    CHECK(r.find("NotReflected") == nullptr);
    CHECK(r.find("Nested") == nullptr);

    // Components vs plain structs.
    CHECK(body->isComponent());
    CHECK(r.get<TestTag>()->isComponent());
    CHECK_FALSE(r.get<Curve>()->isComponent());
    CHECK(r.components().size() == 2);

    // Calling the generated function again doesn't duplicate anything.
    const usize types = r.types().size();
    generated::register_test_types(r);
    CHECK(r.types().size() == types);
    CHECK(body->fields.size() == 18);
}

TEST_CASE("reflect: field kinds come from the C++ types") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    auto kind = [&](const char* n) { return t.field(n)->type->kind; };
    CHECK(kind("mass") == Kind::Float);
    CHECK(t.field("mass")->type->size == 4);
    CHECK(kind("precise") == Kind::Float);
    CHECK(t.field("precise")->type->size == 8);
    CHECK(kind("layer") == Kind::Int);
    CHECK(t.field("layer")->type->isSigned);
    CHECK(t.field("flags")->type->size == 2);
    CHECK_FALSE(t.field("flags")->type->isSigned);
    CHECK(kind("sleeping") == Kind::Bool);
    CHECK(kind("label") == Kind::String);
    CHECK(kind("offset") == Kind::Vec2);
    CHECK(kind("axis") == Kind::Vec3);
    CHECK(kind("tint") == Kind::Vec4);
    CHECK(kind("rotation") == Kind::Quat);
    CHECK(kind("asset") == Kind::Guid);
    CHECK(kind("target") == Kind::Entity);
    CHECK(kind("shape") == Kind::Enum);
    CHECK(t.field("shape")->type->type == typeId<Shape>());
    CHECK(kind("curve") == Kind::Struct);
    CHECK(t.field("curve")->type->type == typeId<Curve>());
    CHECK(kind("keys") == Kind::Vector);
    CHECK(t.field("keys")->type->element->kind == Kind::Struct);
    CHECK(t.field("ids")->type->element->kind == Kind::Int);
    CHECK(t.field("cache") == nullptr);
}

TEST_CASE("reflect: field attributes and display names") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    const FieldInfo& mass = *t.field("mass");
    CHECK(mass.displayName == "Mass");
    CHECK(mass.attributes.number("Min") == 0.0);
    CHECK(mass.attributes.number("Max") == 100.0);
    CHECK(mass.attributes.number("Step") == 0.5);
    CHECK(mass.attributes.text("Tooltip") == "Mass in \"kg\"");
    CHECK_FALSE(mass.attributes.has("Hidden"));
    CHECK_FALSE(mass.attributes.number("Tooltip").has_value());

    CHECK(t.field("tint")->attributes.flag("Color"));
    const FieldInfo& ppu = *t.field("pixelsPerUnit");
    CHECK(ppu.displayName == "Pixels Per Unit");
    CHECK(ppu.attributes.flag("Hidden"));
    CHECK(ppu.attributes.flag("Transient"));
    CHECK(t.field("layer")->attributes.all().empty());
}

TEST_CASE("reflect: reading and writing through field accessors") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    TestBody b;

    const FieldInfo& mass = *t.field("mass");
    CHECK(readFloat(*mass.type, mass.get(&b)) == 1.0);
    writeFloat(*mass.type, mass.get(&b), 42.5);
    CHECK(b.mass == 42.5f);

    const FieldInfo& precise = *t.field("precise");
    writeFloat(*precise.type, precise.get(&b), 0.125);
    CHECK(b.precise == 0.125);

    const FieldInfo& layer = *t.field("layer");
    CHECK(readInt(*layer.type, layer.get(&b)) == -3);
    writeInt(*layer.type, layer.get(&b), -100000);
    CHECK(b.layer == -100000);

    const FieldInfo& flags = *t.field("flags");
    writeInt(*flags.type, flags.get(&b), 65535);
    CHECK(b.flags == 65535);
    CHECK(readInt(*flags.type, flags.get(&b)) == 65535);

    const FieldInfo& sleeping = *t.field("sleeping");
    writeInt(*sleeping.type, sleeping.get(&b), 1);
    CHECK(b.sleeping);

    const FieldInfo& mode = *t.field("mode");
    CHECK(readInt(*mode.type, mode.get(&b)) == -2);
    writeInt(*mode.type, mode.get(&b), 7);
    CHECK(b.mode == SignedMode::Positive);

    *static_cast<std::string*>(t.field("label")->get(&b)) = "renamed";
    CHECK(b.label == "renamed");

    // Const access.
    const TestBody& cb = b;
    CHECK(*static_cast<const std::string*>(t.field("label")->get(static_cast<const void*>(&cb))) == "renamed");

    // Nested struct through its own TypeInfo.
    const TypeInfo& curve = *testRegistry().get<Curve>();
    void* c = t.field("curve")->get(&b);
    writeFloat(*curve.field("end")->type, curve.field("end")->get(c), 3.0);
    CHECK(b.curve.end == 3.0f);
}

TEST_CASE("reflect: vectors are resizable and indexable") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    TestBody b;
    const FieldInfo& keys = *t.field("keys");
    const VectorOps& ops = keys.type->vector;
    void* vec = keys.get(&b);
    CHECK(ops.size(vec) == 0);
    ops.resize(vec, 3);
    CHECK(b.keys.size() == 3);
    static_cast<Curve*>(ops.at(vec, 2))->start = 9.0f;
    CHECK(b.keys[2].start == 9.0f);

    const FieldInfo& ids = *t.field("ids");
    void* idv = ids.get(&b);
    CHECK(ids.type->vector.size(idv) == 3);
    CHECK(readInt(*ids.type->element, ids.type->vector.at(idv, 1)) == 2);
}

TEST_CASE("reflect: enums") {
    Registry& r = testRegistry();
    const EnumInfo* shape = r.getEnum<Shape>();
    REQUIRE(shape != nullptr);
    CHECK(shape->name == "Shape");
    CHECK(shape->values.size() == 3);
    CHECK(shape->nameOf(5) == "Circle");
    CHECK(shape->nameOf(6) == "Capsule");
    CHECK(shape->nameOf(4).empty());
    CHECK(shape->valueOf("Box") == 0);
    CHECK_FALSE(shape->valueOf("Sphere").has_value());

    const EnumInfo* mode = r.findEnum("SignedMode");
    REQUIRE(mode != nullptr);
    CHECK(mode->isSigned);
    CHECK(mode->size == 2);
    CHECK(mode->nameOf(-2) == "Negative");
    CHECK(mode->attributes.text("DisplayName") == "Signed Mode");
}

TEST_CASE("reflect: generic construct, copy and destruct") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    alignas(TestBody) unsigned char a[sizeof(TestBody)];
    alignas(TestBody) unsigned char b[sizeof(TestBody)];
    t.construct(a);
    t.construct(b);
    static_cast<TestBody*>(static_cast<void*>(a))->label = "copied";
    static_cast<TestBody*>(static_cast<void*>(a))->ids.push_back(4);
    t.copy(b, a);
    const TestBody& bb = *static_cast<TestBody*>(static_cast<void*>(b));
    CHECK(bb.label == "copied");
    CHECK(bb.ids.size() == 4);
    CHECK(bb.mass == 1.0f);
    t.destruct(a);
    t.destruct(b);
}

TEST_CASE("reflect: component operations on a World") {
    const TypeInfo& t = *testRegistry().get<TestBody>();
    REQUIRE(t.component.has_value());
    const ComponentOps& ops = *t.component;

    ecs::World w;
    const ecs::Entity e = w.create();
    CHECK_FALSE(ops.has(w, e));
    CHECK(ops.get(w, e) == nullptr);
    void* c = ops.add(w, e);
    REQUIRE(c != nullptr);
    CHECK(ops.has(w, e));
    CHECK(w.has<TestBody>(e));
    writeFloat(*t.field("mass")->type, t.field("mass")->get(c), 7.0);
    CHECK(w.get<TestBody>(e).mass == 7.0f);
    CHECK(ops.get(w, e) == &w.get<TestBody>(e));
    CHECK(ops.remove(w, e));
    CHECK_FALSE(w.has<TestBody>(e));
}

TEST_CASE("reflect: validate reports unreflected field types") {
    struct Holder {
        test::Unregistered u;
    };
    Registry r;
    TypeInfo& t = r.addStruct<Holder>("Holder", "Holder", "Holder", {}, false);
    r.addField<&Holder::u>(t, "u", "U", {});
    const std::vector<std::string> problems = r.validate();
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].find("Holder.u") != std::string::npos);
}
