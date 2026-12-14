// Proposals from AI agents (M3-B0, D-165): parsing, checking, applying, and applying as one undo step.

#include "AssistApply.h"
#include "EditorCommands.h"
#include "EditorContext.h"

#include "assist/Proposal.h"
#include "assist/ValueJson.h"

#include <ayana/assets/Project.h>
#include <ayana/reflect/Registry.h>
#include <ayana/scene/Components.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;

namespace {

assist::Proposal parsed(const std::string& json) {
    assist::Proposal p;
    const std::string error = assist::parseProposal(Json::parse(json), p);
    REQUIRE_MESSAGE(error.empty(), error);
    return p;
}

std::string parseError(const std::string& json) {
    assist::Proposal p;
    return assist::parseProposal(Json::parse(json), p);
}

std::string checkError(const scene::Scene& s, const std::string& json) { return assist::check(parsed(json), s, nullptr); }

scene::EntityId named(const scene::Scene& s, const std::string& name) {
    for (const scene::EntityId e : s.all())
        if (s.name(e) == name) return e;
    return scene::kNoEntity;
}

// An editor context without a window, as in test_editor_commands.cpp.
struct Editor {
    scene::Scene scene{"Test"};
    render::Camera camera;
    EditorContext ctx;
    assets::Project project;
    EditorCommands commands{ctx};
    std::filesystem::path root;

    Editor() {
        root = std::filesystem::temp_directory_path() / ("ayana-proposal-tests-" + std::to_string(std::rand()));
        std::filesystem::create_directories(root / "Assets");
        project.root = root;
        project.name = "Test";
        ctx.scene = &scene;
        ctx.camera = &camera;
        ctx.commands = &commands;
        ctx.project = &project;
        commands.endFrame(); // baseline
    }
    ~Editor() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

constexpr const char* kCrate = R"({
    "title": "Create Crate",
    "operations": [
        {"op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0], "as": "crate"},
        {"op": "set", "target": "$crate", "component": "Collider2D", "fields": {"density": 3}},
        {"op": "set", "target": "$crate", "component": "EntityInfo", "fields": {"tag": "Pickup"}}
    ]})";

} // namespace

TEST_CASE("proposals: the JSON must have the right shape, and errors say where") {
    CHECK(parseError("[]").find("operations") != std::string::npos);
    CHECK(parseError(R"({"operations": []})").find("non-empty") != std::string::npos);
    CHECK(parseError(R"({"operations": [], "extra": 1})").find("extra") != std::string::npos);
    CHECK(parseError(R"({"operations": [{"op": "move"}]})").starts_with("operations[0]: unknown op 'move'"));
    CHECK(parseError(R"({"operations": [{"op": "create", "kind": "Dragon"}]})").find("kinds: Empty, Cube") !=
          std::string::npos);
    CHECK(parseError(R"({"operations": [{"op": "create", "kind": "Cube", "colour": 1}]})").find("colour") !=
          std::string::npos);
    CHECK(parseError(R"({"operations": [{"op": "create", "kind": "Cube", "position": [1, 2]}]})").find("[x, y, z]") !=
          std::string::npos);
    CHECK(parseError(R"({"operations": [{"op": "create", "kind": "Cube", "as": "a"},
                                         {"op": "create", "kind": "Cube", "as": "a"}]})")
              .starts_with("operations[1]"));
    CHECK(parseError(R"({"operations": [{"op": "rename", "target": "x"}]})").find("needs \"name\"") != std::string::npos);
    CHECK(parseError(R"({"operations": [{"op": "reparent", "target": "x"}]})").find("null for the scene root") !=
          std::string::npos);
    CHECK(parseError(kCrate).empty());
}

TEST_CASE("proposals: check() finds wrong objects, components, fields and values without changing the scene") {
    scene::Scene s("Test");
    const scene::EntityId player = s.create("Player");
    const std::string guid = s.guid(player).toString();
    const usize before = s.size();

    CHECK(checkError(s, kCrate).empty());
    CHECK(s.size() == before); // checked on a copy

    CHECK(checkError(s, R"({"operations": [{"op": "delete", "target": "0123456789abcdef0123456789abcdef"}]})")
              .find("no object with Guid") != std::string::npos);
    CHECK(checkError(s, R"({"operations": [{"op": "delete", "target": "$later"}]})").find("isn't created") !=
          std::string::npos);
    const std::string target = "\"target\": \"" + guid + "\"";
    auto withTarget = [&](const std::string& rest) {
        return checkError(s, ("{\"operations\": [{" + target + ", " + rest + "}]}").c_str());
    };
    CHECK(withTarget(R"("op": "set", "component": "Wings")").find("unknown component 'Wings'") != std::string::npos);
    CHECK(withTarget(R"("op": "set", "component": "Hierarchy")").find("managed by the editor") != std::string::npos);
    CHECK(withTarget(R"("op": "set", "component": "Collider2D", "fields": {"wobble": 1})").find("no field 'wobble'") !=
          std::string::npos);
    CHECK(withTarget(R"("op": "set", "component": "Collider2D", "fields": {"density": "heavy"})")
              .find("density: expected a number") != std::string::npos);
    CHECK(withTarget(R"("op": "set", "component": "EntityInfo", "fields": {"layer": 99})").find("outside 0 to 15") !=
          std::string::npos);
    CHECK(withTarget(R"("op": "set", "component": "Transform", "fields": {"position": [1, 2]})")
              .find("array of 3 numbers") != std::string::npos);
    CHECK(withTarget(R"("op": "remove_component", "component": "Transform")").find("keeps its Transform") !=
          std::string::npos);
    CHECK(withTarget(R"("op": "remove_component", "component": "Collider2D")").find("has no Collider2D") !=
          std::string::npos);
    CHECK(withTarget(R"("op": "reparent", "parent": ")" + guid + "\"").find("under itself") != std::string::npos);
    CHECK(parseError("{\"operations\": [{" + target + R"(, "op": "instantiate", "prefab": "Prefabs/Coin.prefab"}]})")
              .find("doesn't take \"target\"") != std::string::npos);
    CHECK(s.size() == before);
}

TEST_CASE("proposals: apply() makes the objects, sets the fields and reports the new Guids") {
    scene::Scene s("Test");
    assist::SceneExecutor executor(s, nullptr);
    const assist::ApplyResult r = assist::apply(parsed(kCrate), s, executor);
    REQUIRE_MESSAGE(r.error.empty(), r.error);
    const scene::EntityId crate = named(s, "Crate");
    REQUIRE(crate != scene::kNoEntity);
    CHECK(r.created.at("crate") == s.guid(crate));
    CHECK(s.has<scene::MeshRenderer>(crate)); // what the Create menu gives a Cube
    REQUIRE(s.has<scene::Collider2D>(crate)); // `set` adds a component the object doesn't have
    CHECK(s.get<scene::Collider2D>(crate)->density == 3.0f);
    CHECK(s.info(crate).tag == "Pickup");
    CHECK(s.transform(crate).position.x == 2.0f);

    const assist::ApplyResult more = assist::apply(
        parsed(R"({"operations": [
            {"op": "create", "kind": "Empty", "name": "Pickups", "as": "group"},
            {"op": "reparent", "target": ")" + std::string(s.guid(crate).toString()) + R"(", "parent": "$group"},
            {"op": "remove_component", "target": ")" + s.guid(crate).toString() + R"(", "component": "Collider2D"},
            {"op": "rename", "target": "$group", "name": "Loot"}]})"),
        s, executor);
    REQUIRE_MESSAGE(more.error.empty(), more.error);
    CHECK(s.name(s.parent(crate)) == "Loot");
    CHECK_FALSE(s.has<scene::Collider2D>(crate));
}

TEST_CASE("proposals: describe() gives one line per operation, naming objects") {
    scene::Scene s("Test");
    const scene::EntityId player = s.create("Player");
    const std::vector<std::string> lines = assist::describe(
        parsed((R"({"operations": [
            {"op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0], "as": "crate"},
            {"op": "set", "target": "$crate", "component": "Collider2D", "fields": {"density": 3}},
            {"op": "reparent", "target": "$crate", "parent": ")" + s.guid(player).toString() + R"("},
            {"op": "delete", "target": ")" + s.guid(player).toString() + R"("}]})")
                   .c_str()),
        s);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "Create Cube 'Crate' at (2, 0, 0)");
    CHECK(lines[1] == "Set Collider2D on 'Crate': density = 3");
    CHECK(lines[2] == "Move 'Crate' under 'Player'");
    CHECK(lines[3] == "Delete 'Player'");
}

TEST_CASE("proposals: an accepted Proposal is ONE named undo step in the editor") {
    Editor ed;
    const usize before = ed.scene.size();
    const assist::ApplyResult r = applyProposal(ed.ctx, ed.commands, parsed(kCrate), "Claude Code: Create Crate");
    REQUIRE_MESSAGE(r.error.empty(), r.error);
    REQUIRE(ed.commands.undoCount() == 1);
    CHECK(ed.commands.undoName(0) == "Claude Code: Create Crate");
    const scene::EntityId crate = named(ed.scene, "Crate");
    REQUIRE(crate != scene::kNoEntity);
    CHECK(ed.scene.transform(crate).position.x == 2.0f);
    REQUIRE(ed.scene.has<scene::Collider2D>(crate));
    CHECK(ed.scene.get<scene::Collider2D>(crate)->density == 3.0f);

    ed.commands.undo(); // one Ctrl+Z removes all of it
    CHECK(ed.scene.size() == before);
    CHECK(named(ed.scene, "Crate") == scene::kNoEntity);
    ed.commands.redo();
    const scene::EntityId again = named(ed.scene, "Crate");
    REQUIRE(again != scene::kNoEntity);
    CHECK(ed.scene.guid(again) == r.created.at("crate"));
    CHECK(ed.scene.get<scene::Collider2D>(again)->density == 3.0f);
}

TEST_CASE("proposals: values convert to JSON and back; components have schemas") {
    scene::Scene s("Test");
    const scene::EntityId e = s.create("Box");
    s.transform(e).position = {1.5f, -2.0f, 0.25f};
    const reflect::TypeInfo* transform = reflect::registry().find("Transform");
    REQUIRE(transform);
    const Json j = assist::componentToJson(*transform, &s.transform(e), s);
    CHECK(j["position"] == Json::array({1.5, -2.0, 0.25}));

    const reflect::TypeInfo* collider = reflect::registry().find("Collider2D");
    REQUIRE(collider);
    const Json schema = assist::schemaOf(*collider);
    CHECK(schema["type"] == "object");
    CHECK(schema["properties"].contains("density"));
    CHECK(schema["properties"]["density"]["type"] == "number");
}
