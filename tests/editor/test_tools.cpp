// The tools outside AI agents call (M3-B0): the list, its schemas, and the read tools.

#include "assist/Proposal.h"
#include "assist/Tools.h"

#include <ayana/core/Log.h>
#include <ayana/scene/Components.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;
namespace fs = std::filesystem;

namespace {

// A project folder with a few assets, a manifest and a scene.
struct Project {
    fs::path root;
    assets::Project project;
    assets::AssetDatabase db;
    scene::Scene scene{"Level 1"};
    scene::EntityId player{}, sword{}, coin{};
    assist::ToolContext ctx;

    Project() {
        root = fs::temp_directory_path() / ("ayana-tools-test-" + std::to_string(std::rand()));
        fs::create_directories(root / "Assets/Scripts");
        fs::create_directories(root / "Assets/Prefabs");
        fs::create_directories(root / "Library");
        std::ofstream(root / "Assets/Scripts/player.lua") << "print('hi')";
        std::ofstream(root / "Assets/Prefabs/Coin.prefab") << "";
        std::ofstream(root / "Library/ayana-manifest.json") << R"({"functions": [
            {"name": "audio_play", "doc": "Plays a sound asset once.", "attributes": {"Group": "audio", "Name": "play"},
             "returns": {"kind": "void"},
             "params": [{"name": "path", "type": {"kind": "string"}, "default": null},
                        {"name": "volume", "type": {"kind": "float"}, "default": "1.0f"}]}]})";
        project.name = "Test";
        project.root = root;
        project.startScene = "Scenes/Main.scene";
        REQUIRE(db.open(project.assetsDir()));
        player = scene.create("Player");
        scene.set(player, scene::Collider2D{.density = 4.0f});
        sword = scene.create("Sword", player);
        coin = scene.create("Coin");
        ctx.scene = &scene;
        ctx.scenePath = "Scenes/Main.scene";
        ctx.project = &project;
        ctx.assets = &db;
        ctx.selection = {coin, player};
        ctx.manifest = root / "Library/ayana-manifest.json";
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    assist::ToolResult run(const char* tool, const Json& args = Json::object()) const {
        const assist::Tool* t = assist::findTool(tool);
        REQUIRE(t);
        return assist::runReadTool(*t, args, ctx);
    }
};

} // namespace

TEST_CASE("tools: a fixed list, each with a description and an object schema") {
    const auto& list = assist::tools();
    REQUIRE(list.size() >= 7);
    std::set<std::string> names;
    for (const assist::Tool& t : list) {
        CAPTURE(t.name);
        CHECK(names.insert(t.name).second);
        CHECK_FALSE(t.description.empty());
        CHECK(t.inputSchema["type"] == "object");
        CHECK(t.inputSchema.contains("properties"));
    }
    CHECK(assist::findTool("propose")->kind == assist::Tool::Kind::Propose);
    CHECK(assist::findTool("get_scene")->kind == assist::Tool::Kind::Read);
    CHECK(assist::findTool("nope") == nullptr);
    // propose's schema lists the create kinds and the ops.
    const Json& op = assist::findTool("propose")->inputSchema["properties"]["operations"]["items"];
    CHECK(op["properties"]["kind"]["enum"].size() == assist::createKinds().size());
    CHECK(op["properties"]["op"]["enum"].size() == 10);
}

TEST_CASE("tools: get_project, get_scene, get_entity and get_selection read the open project") {
    Project p;
    const assist::ToolResult project = p.run("get_project");
    REQUIRE_MESSAGE(project.error.empty(), project.error);
    CHECK(project.value["name"] == "Test");
    CHECK(project.value["openScene"]["path"] == "Scenes/Main.scene");
    CHECK(project.value["assets"]["script"] == 1);
    CHECK(project.value["scriptLanguages"] == Json::array({"lua"}));

    const assist::ToolResult scene = p.run("get_scene");
    REQUIRE_MESSAGE(scene.error.empty(), scene.error);
    CHECK(scene.value["objectCount"] == 3);
    const Json& roots = scene.value["objects"];
    REQUIRE(roots.size() == 2);
    CHECK(roots[0]["name"] == "Player");
    CHECK(roots[0]["components"] == Json::array({"Collider2D"}));
    CHECK(roots[0]["children"][0]["name"] == "Sword");
    CHECK(p.run("get_scene", {{"depth", 0}}).value["objects"][0]["childCount"] == 1);
    CHECK(p.run("get_scene", {{"limit", 1}}).value.contains("truncated"));
    CHECK(p.run("get_scene", {{"root", p.scene.guid(p.sword).toString()}}).value["objects"].size() == 1);

    const assist::ToolResult entity = p.run("get_entity", {{"target", p.scene.guid(p.player).toString()}});
    REQUIRE_MESSAGE(entity.error.empty(), entity.error);
    CHECK(entity.value["components"]["Collider2D"]["density"] == 4.0);
    CHECK(entity.value["components"].contains("Transform"));
    CHECK(entity.value["components"].contains("EntityInfo"));
    CHECK_FALSE(entity.value["components"].contains("Hierarchy")); // managed by the editor
    CHECK(entity.value["children"][0]["name"] == "Sword");
    CHECK(entity.value["parent"].is_null());

    const Json selection = p.run("get_selection").value["selection"];
    REQUIRE(selection.size() == 2);
    CHECK(selection[1]["name"] == "Player");
}

TEST_CASE("tools: list_assets and get_api") {
    Project p;
    const Json all = p.run("list_assets").value["assets"];
    CHECK(all.size() == 2);
    const Json prefabs = p.run("list_assets", {{"type", "prefab"}}).value["assets"];
    REQUIRE(prefabs.size() == 1);
    CHECK(prefabs[0]["path"] == "Prefabs/Coin.prefab");
    CHECK(p.run("list_assets", {{"folder", "Scripts/"}}).value["assets"].size() == 1);

    const Json components = p.run("get_api", {{"query", "collider2d"}}).value["components"];
    REQUIRE(components.size() == 1);
    CHECK(components[0]["fields"].contains("density"));
    CHECK(p.run("get_api", {{"section", "kinds"}}).value["kinds"][1] == "Cube");
    const Json functions = p.run("get_api", {{"section", "functions"}, {"query", "sound"}}).value["functions"];
    REQUIRE(functions.size() == 1);
    CHECK(functions[0]["signature"] == "audio.play(path: string, volume: float = 1.0f) -> void");
}

TEST_CASE("tools: wrong arguments are errors the agent can read") {
    Project p;
    CHECK(p.run("get_project", {{"verbose", true}}).error.find("this tool takes none") != std::string::npos);
    CHECK(p.run("get_scene", {{"depht", 1}}).error.find("arguments: root, depth, limit") != std::string::npos);
    CHECK(p.run("get_scene", {{"depth", -1}}).error.find("depth") != std::string::npos);
    CHECK(p.run("get_entity").error.find("needs \"target\"") != std::string::npos);
    CHECK(p.run("get_entity", {{"target", "abc"}}).error.find("no object with Guid") != std::string::npos);
    CHECK(p.run("get_api", {{"section", "everything"}}).error.find("components, kinds, functions or nodes") != std::string::npos);

    assist::ToolContext empty;
    CHECK(assist::runReadTool(*assist::findTool("get_scene"), Json::object(), empty).error == "no scene is open");
    CHECK(assist::runReadTool(*assist::findTool("get_project"), Json::object(), empty).error == "no project is open");
}

TEST_CASE("tools: get_console, get_hot_reload, and the run tools' arguments") {
    Project p;
    log::info("tools test: a line to find {}", 42);
    const assist::ToolResult console = p.run("get_console", {{"query", "a line to find 42"}});
    REQUIRE(console.error.empty());
    REQUIRE(console.value["entries"].size() == 1);
    CHECK(console.value["entries"][0]["level"] == "info");
    const u64 newest = console.value["newest"];
    CHECK(p.run("get_console", {{"since", newest}, {"query", "a line to find"}}).value["entries"].empty());
    CHECK(p.run("get_hot_reload").value["state"] == "none");
    p.ctx.hotReload = {{"state", "failed"}, {"language", "Lua"}};
    CHECK(p.run("get_hot_reload").value["state"] == "failed");

    const assist::Tool& playtest = *assist::findTool("playtest");
    CHECK(assist::findTool("play")->kind == assist::Tool::Kind::Run);
    CHECK(assist::checkRunArguments(*assist::findTool("play"), Json::object()).empty());
    CHECK_FALSE(assist::checkRunArguments(*assist::findTool("stop"), {{"now", true}}).empty());
    std::string error;
    const std::vector<std::string> args = assist::playtestArguments(
        {{"seconds", 2}, {"seed", 3}, {"watch", {"Player.position", "=math.random(10)"}}, {"hold", {"d@0.2-1.5"}}}, error);
    CHECK(error.empty());
    CHECK(args == std::vector<std::string>{"--max-seconds", "2", "--seed", "3", "--watch", "Player.position", "--watch",
                                           "=math.random(10)", "--hold", "d@0.2-1.5"});
    CHECK(assist::playtestArguments(Json::object(), error) == std::vector<std::string>{"--max-seconds", "5"});
    // Strings go through a shell: anything it would read is refused.
    for (const char* bad : {"=print(\"x\")", "%PATH%", "$(rm)", "`id`", "a\\b", "x!y", "a^b"}) {
        assist::playtestArguments({{"watch", {bad}}}, error);
        CHECK_MESSAGE(!error.empty(), bad);
    }
    CHECK_FALSE(assist::checkRunArguments(playtest, {{"seconds", 61}}).empty());
    CHECK_FALSE(assist::checkRunArguments(playtest, {{"seconds", 0}}).empty());
    CHECK_FALSE(assist::checkRunArguments(playtest, {{"fps", 30}}).empty());
}
