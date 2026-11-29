#include "EditorCommands.h"
#include "EditorContext.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace ayana;
using namespace ayana::editor;
namespace fs = std::filesystem;

namespace {

std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
void writeFile(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }

// A scene, an editor context and a temporary project folder (Assets/ and Library/).
struct Fixture {
    scene::Scene scene{"Test"};
    render::Camera camera;
    EditorContext ctx;
    assets::Project project;
    EditorCommands commands{ctx};
    fs::path root;

    Fixture() {
        root = fs::temp_directory_path() / ("ayana-editor-tests-" + std::to_string(std::rand()));
        fs::remove_all(root);
        fs::create_directories(root / "Assets");
        project.root = root;
        project.name = "Test";
        ctx.scene = &scene;
        ctx.camera = &camera;
        ctx.commands = &commands;
        ctx.project = &project;
        commands.endFrame(); // baseline
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    usize count() const { return scene.size(); }
};

} // namespace

TEST_CASE("a step groups several commands into one undo step") {
    Fixture f;
    const usize before = f.count();
    f.commands.beginStep("Assist: Create Crate");
    const scene::EntityId crate = f.commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{2, 0, 0});
    f.commands.rename(crate, "Crate");
    f.commands.beginStep("nested"); // nested steps belong to the outer one
    f.commands.create(EditorCommands::Create::Sphere, scene::kNoEntity, math::vec3{0, 1, 0});
    f.commands.endStep();
    f.commands.endFrame(); // frames inside a step don't commit
    CHECK(f.commands.undoCount() == 0);
    f.commands.endStep();
    REQUIRE(f.commands.undoCount() == 1);
    CHECK(f.commands.undoName(0) == "Assist: Create Crate");
    CHECK(f.count() == before + 2);

    f.commands.undo();
    CHECK(f.count() == before);
    f.commands.redo();
    CHECK(f.count() == before + 2);
    bool found = false;
    for (const scene::EntityId e : f.scene.all()) found |= f.scene.name(e) == "Crate";
    CHECK(found);
}

TEST_CASE("edits before a step are their own step") {
    Fixture f;
    f.commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{});
    f.commands.beginStep("Group");
    f.commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{1, 0, 0});
    f.commands.endStep();
    CHECK(f.commands.undoCount() == 2);
}

TEST_CASE("created files are undone into staging and redone back, with their .meta") {
    Fixture f;
    const fs::path file = f.root / "Assets" / "New.scene";
    writeFile(file, "scene");
    writeFile(fs::path(file) += ".meta", "ayana-meta 1\nguid 0123\n");
    f.commands.beginCommand("New Scene");
    f.commands.recordCreated(file);
    f.commands.endFrame();
    REQUIRE(f.commands.undoCount() == 1);
    CHECK(f.commands.undoName(0) == "New Scene");

    f.commands.undo();
    CHECK_FALSE(fs::exists(file));
    CHECK_FALSE(fs::exists(fs::path(file) += ".meta"));
    CHECK(fs::exists(f.root / "Library" / "Deleted"));
    f.commands.redo();
    CHECK(readFile(file) == "scene");
    CHECK(readFile(fs::path(file) += ".meta") == "ayana-meta 1\nguid 0123\n");
}

TEST_CASE("deleting goes to staging; undo restores it; purge empties staging") {
    Fixture f;
    const fs::path file = f.root / "Assets" / "coin.png";
    writeFile(file, "png");
    writeFile(fs::path(file) += ".meta", "meta");
    f.commands.beginCommand("Delete coin.png");
    CHECK(f.commands.removeToStaging(file).empty());
    f.commands.endFrame();
    CHECK_FALSE(fs::exists(file));
    CHECK(readFile(f.root / "Library" / ".gitignore").find('*') != std::string::npos);

    f.commands.undo();
    CHECK(readFile(file) == "png");
    CHECK(readFile(fs::path(file) += ".meta") == "meta");
    f.commands.redo();
    CHECK_FALSE(fs::exists(file));

    std::vector<std::string> trashed;
    f.commands.purgeStaging([&](const std::string& p) {
        trashed.push_back(p);
        std::error_code ec;
        fs::remove_all(p, ec);
        return true;
    });
    CHECK(trashed.size() == 2); // the file and its sidecar
    CHECK(fs::is_empty(f.root / "Library" / "Deleted"));
}

TEST_CASE("renames undo and redo") {
    Fixture f;
    const fs::path a = f.root / "Assets" / "a.lua", b = f.root / "Assets" / "b.lua";
    writeFile(a, "x");
    fs::rename(a, b);
    f.commands.beginCommand("Rename a.lua to b.lua");
    f.commands.recordMove(a, b);
    f.commands.endFrame();
    f.commands.undo();
    CHECK(fs::exists(a));
    CHECK_FALSE(fs::exists(b));
    f.commands.redo();
    CHECK(fs::exists(b));
}

TEST_CASE("file writes merge within a step and restore both ways") {
    Fixture f;
    const fs::path file = f.root / "project.ayana";
    writeFile(file, "name = A\n");
    std::vector<fs::path> restored;
    f.commands.onFileRestored = [&](const fs::path& p) { restored.push_back(p); };
    // Typing "B", then "BC" in one field: one step from A to BC.
    f.commands.markEdit("Change Project Settings");
    writeFile(file, "name = B\n");
    f.commands.recordWrite(file, "name = A\n", "name = B\n");
    writeFile(file, "name = BC\n");
    f.commands.recordWrite(file, "name = B\n", "name = BC\n");
    f.commands.endFrame();
    REQUIRE(f.commands.undoCount() == 1);
    CHECK(f.commands.undoName(0) == "Change Project Settings");

    f.commands.undo();
    CHECK(readFile(file) == "name = A\n");
    CHECK(restored.size() == 1);
    f.commands.redo();
    CHECK(readFile(file) == "name = BC\n");
    CHECK(restored.size() == 2);
}

TEST_CASE("one step can hold scene edits and file changes") {
    Fixture f;
    const fs::path file = f.root / "Assets" / "Crate.prefab";
    const usize before = f.count();
    f.commands.beginStep("Create Prefab Crate");
    f.commands.create(EditorCommands::Create::Cube, scene::kNoEntity, math::vec3{});
    writeFile(file, "prefab");
    f.commands.recordCreated(file);
    f.commands.endStep();
    REQUIRE(f.commands.undoCount() == 1);
    f.commands.undo();
    CHECK(f.count() == before);
    CHECK_FALSE(fs::exists(file));
    f.commands.redo();
    CHECK(f.count() == before + 1);
    CHECK(fs::exists(file));
}
