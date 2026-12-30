#include "Recovery.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace ayana;
using namespace ayana::editor;
namespace fs = std::filesystem;

namespace {

struct Folder {
    fs::path root;
    explicit Folder(const char* name) : root(fs::temp_directory_path() / "ayana-recovery-tests" / name) {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Folder() { fs::remove_all(root); }
    fs::path recovery() const { return root / "Library" / "Recovery"; }
    int files(const char* extension) const {
        int n = 0;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(recovery(), ec)) n += e.path().extension() == extension;
        return n;
    }
};

Recovery::Copy copyOf(const char* text, i64 at = 100) { return {"Scenes/Main.scene", "Main", at, text}; }

} // namespace

TEST_CASE("recovery: a running editor's copy isn't offered; once its session is gone it is") {
    const Folder folder("live");
    Recovery other;
    other.open(folder.root);
    {
        Recovery crashed;
        crashed.open(folder.root);
        REQUIRE(crashed.write(copyOf("line one\n---\nline two\n")));
        CHECK(other.orphans().empty()); // its lock is held: still running
        // Destroyed without close(true), as when the process dies: the lock goes, the copy stays.
    }
    const auto found = other.orphans();
    REQUIRE(found.size() == 1);
    CHECK(found[0].copy.scene == "line one\n---\nline two\n"); // exactly what was written
    CHECK(found[0].copy.scenePath == "Scenes/Main.scene");
    CHECK(found[0].copy.sceneName == "Main");
    CHECK(found[0].copy.savedAt == 100);
    other.discard(found[0]);
    CHECK(other.orphans().empty());
    CHECK(folder.files(".recovery") == 0);
}

TEST_CASE("recovery: closing properly leaves nothing; newest copies come first") {
    const Folder folder("close");
    Recovery r;
    r.open(folder.root);
    CHECK_FALSE(fs::exists(folder.recovery())); // nothing is created until there's something to keep
    REQUIRE(r.write(copyOf("a")));
    REQUIRE(r.write(copyOf("b"))); // replaces, doesn't add
    CHECK(folder.files(".recovery") == 1);
    r.close(true);
    CHECK(folder.files(".recovery") == 0);
    CHECK(folder.files(".lock") == 0);

    for (const i64 at : {200, 300}) {
        Recovery gone;
        gone.open(folder.root);
        REQUIRE(gone.write(copyOf("x", at)));
    }
    r.open(folder.root);
    const auto found = r.orphans();
    REQUIRE(found.size() == 2);
    CHECK(found[0].copy.savedAt == 300);
}

TEST_CASE("recovery: a damaged copy is kept aside, never offered or deleted") {
    const Folder folder("damaged");
    {
        Recovery gone;
        gone.open(folder.root);
        REQUIRE(gone.write(copyOf("0123456789")));
    }
    for (const auto& e : fs::directory_iterator(folder.recovery()))
        if (e.path().extension() == ".recovery") fs::resize_file(e.path(), fs::file_size(e.path()) - 4); // cut short
    std::ofstream(folder.recovery() / "junk.recovery") << "not a recovery file";
    Recovery r;
    r.open(folder.root);
    CHECK(r.orphans().empty());
    CHECK(folder.files(".unreadable") == 2);
}

TEST_CASE("recovery: copies after a while with unsaved edits, clears when there are none, waits during Play") {
    const Folder folder("timing");
    Recovery r;
    CHECK((r.update(1000.0f, true, false) == Recovery::Action::Nothing)); // no project
    r.open(folder.root);
    CHECK((r.update(Recovery::kIntervalSeconds - 1.0f, true, false) == Recovery::Action::Nothing));
    CHECK((r.update(2.0f, true, false) == Recovery::Action::Write));
    CHECK((r.update(2.0f, true, false) == Recovery::Action::Nothing)); // the clock starts again
    REQUIRE(r.write(copyOf("a")));
    CHECK((r.update(1000.0f, true, true) == Recovery::Action::Nothing)); // Play
    CHECK((r.update(0.1f, false, true) == Recovery::Action::Nothing));
    CHECK((r.update(0.1f, false, false) == Recovery::Action::Clear)); // saved
    r.clear();
    CHECK_FALSE(r.hasCopy());
    CHECK((r.update(0.1f, false, false) == Recovery::Action::Nothing));
}

TEST_CASE("recovery: code beside the scene, or alone") {
    const Folder folder("code");
    for (const std::string scene : {"", "line\n---\ncode 3 x\n"}) {
        const std::vector<Recovery::Copy::Code> code{{"Assets/Scripts/my coin.lua", "-- a\n---\n"}, {"Source/Player.cpp", ""}, {"Assets/Scripts/Coin.cs", "// é\r\n"}};
        {
            Recovery crashed;
            crashed.open(folder.root);
            Recovery::Copy copy = copyOf(scene.c_str());
            copy.code = code;
            REQUIRE(crashed.write(copy));
        }
        Recovery other;
        other.open(folder.root);
        const auto found = other.orphans();
        REQUIRE(found.size() == 1);
        CHECK(found[0].copy.scene == scene);
        CHECK(found[0].copy.code == code);
        // Cut short: set aside, not half restored.
        fs::resize_file(found[0].file, fs::file_size(found[0].file) - 1);
        CHECK(other.orphans().empty());
        CHECK(folder.files(".unreadable") >= 1);
    }
}
