// The help while a script is written (TODO 8.2, D-420): the same questions in Lua, C# and C++, answered by the real thing behind each.
#include "../code/CodeHelp.h"

#include <doctest/doctest.h>

#include <ayana/core/Paths.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <ostream>
#include <thread>

using namespace ayana;
using namespace ayana::editor;
namespace fs = std::filesystem;
using Ask = CodeQuestion::Ask;

namespace {

struct Project {
    fs::path root = fs::temp_directory_path() / "ayana code help \xC3\xA9"; // a space and a letter that isn't ASCII, as in people's folders
    CodeHelpSetup setup;
    Project() {
        root = fs::path(std::u8string(u8"ayana code help é"));
        root = fs::temp_directory_path() / root;
        fs::remove_all(root);
        fs::create_directories(root / "Assets/Scripts");
        fs::create_directories(root / "Source");
        setup.project = fs::canonical(root);
        root = setup.project;
        setup.luaDefinitions = AYANA_LUA_DEFINITIONS;
        setup.moduleSdk = AYANA_MODULE_SDK_DIR;
#if defined(AYANA_TEST_MANAGED)
        setup.managed = AYANA_TEST_MANAGED;
        setup.dotnet = AYANA_TEST_DOTNET;
#endif
        const std::string clangd = findTool({}, "clangd");
        if (clangd != "clangd") setup.clangd = clangd;
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

// A text with a "|" where the cursor is.
CodeQuestion question(CodeLanguage language, const fs::path& file, std::string text, Ask ask) {
    CodeQuestion q{.ask = ask, .language = language, .file = file, .state = 7};
    if (const usize at = text.find('|'); at != std::string::npos) {
        text.erase(at, 1);
        q.at.line = static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n'));
        const usize line = text.rfind('\n', at == 0 ? 0 : at - 1);
        q.at.column = static_cast<int>(at - (line == std::string::npos || at == 0 ? 0 : line + 1));
    }
    q.text = std::move(text);
    return q;
}

CodeAnswer answerOf(CodeHelp& help, CodeQuestion q) {
    const Ask ask = q.ask;
    help.ask(std::move(q));
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < until) {
        for (CodeAnswer& a : help.take())
            if (a.ask == ask) return a;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    FAIL("no answer");
    return {};
}

const CodeOffer* offer(const CodeAnswer& a, std::string_view name) {
    const auto it = std::ranges::find(a.offers, name, &CodeOffer::name);
    return it == a.offers.end() ? nullptr : &*it;
}

std::string said(const CodeAnswer& a) {
    std::string s;
    for (const CodeProblem& p : a.problems) s += std::to_string(p.range.from.line + 1) + ":" + std::to_string(p.range.from.column + 1) + " " + p.message + "\n";
    return s;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST_CASE("code help: Lua") {
    Project p;
    CodeHelp help;
    help.setup(p.setup);
    const auto ask = [&](const char* text, Ask kind) { return answerOf(help, question(CodeLanguage::Lua, p.root / "Assets/Scripts/a.lua", text, kind)); };

    CodeAnswer a = ask("function on_update(self, dt)\n    self.po|\nend\n", Ask::Offers);
    CHECK(help.notice(CodeLanguage::Lua) == "");
    REQUIRE(offer(a, "position"));
    CHECK(offer(a, "position")->detail == "vector");
    CHECK(offer(a, "position")->doc == "The position in world space.");
    REQUIRE(offer(a, "play_clip"));
    CHECK(offer(a, "play_clip")->call);
    CHECK(offer(a, "play_clip")->colon); // self.play_clip -> self:play_clip

    a = ask("scene.|", Ask::Offers);
    REQUIRE(offer(a, "find"));
    CHECK(offer(a, "find")->detail.find("name: string") != std::string::npos);
    CHECK(offer(a, "find")->doc != "");
    a = ask("properties = { speed = 5, jump = range(3, 1, 9), name = \"x\" }\nfunction on_start(self)\n    print(properties.|)\nend\n", Ask::Offers);
    REQUIRE(a.offers.size() == 3);
    CHECK(offer(a, "jump")->detail == "number");
    a = ask("local speed = 3\nfunction on_start(self)\n    |\nend\n", Ask::Offers);
    CHECK(offer(a, "speed"));
    CHECK(offer(a, "scene"));
    CHECK(offer(a, "local"));

    a = ask("on_up|\n", Ask::Offers);
    REQUIRE(offer(a, "on_update"));
    CHECK(offer(a, "on_update")->insert == "function on_update(self, dt)\n\t$0\nend");
    a = ask("function on_|\n", Ask::Offers);
    REQUIRE(offer(a, "on_start"));
    CHECK(offer(a, "on_start")->insert.starts_with("on_start(self)"));

    a = ask("local s = 1\nfunction on_start(self)\n    self:play_clip(\"walk\", |\nend\n", Ask::Call);
    CHECK(a.title.starts_with("self:play_clip(clip: string"));
    CHECK(a.title.ends_with(")"));
    CHECK(a.doc != "");
    CHECK(a.param == 1);
    REQUIRE(a.params.size() > 1);
    CHECK(a.title.substr(static_cast<usize>(a.params[0].first), 12) == "clip: string");

    a = ask("function on_update(self, dt)\n    local d = sc|ene.find(\"Door\")\nend\n", Ask::Hover);
    CHECK(a.title.starts_with("scene: "));
    a = ask("function on_update(self, dt)\n    local d = scene.fi|nd(\"Door\")\nend\n", Ask::Hover);
    CAPTURE(a.title);
    CHECK(a.title.starts_with("scene.find(name: string"));
    CHECK(a.doc != "");
    a = ask("function on_update(self, dt)\n    print(d|t)\nend\n", Ask::Hover);
    CHECK(a.title == "dt: number");

    // Places on a line where types were written in for the analysis.
    a = ask("function on_update(self, dt) print(nothing) end\n", Ask::Check);
    REQUIRE(a.problems.size() == 1);
    CHECK(a.problems[0].range == CodeRange{{0, 35}, {0, 42}});
    CHECK(a.problems[0].error);
    a = ask("function on_update(self, dt)\n    self.positon = vec(0, 0, 0)\n    scene.findd(\"x\")\nend\n", Ask::Check);
    INFO(said(a));
    REQUIRE(a.problems.size() == 2);
    CHECK(a.problems[0].message == "There's no \"positon\" in Entity");
    CHECK(a.problems[0].range == CodeRange{{1, 9}, {1, 16}});
    CHECK(a.problems[1].message == "There's no \"findd\" in scene");
    a = ask("function on_start(self)\n    self:set_text(3)\n    self:play_clip(5)\n    turns, found = 0, 0\n    print(turns + found, self:play_clip())\nend\n", Ask::Check);
    INFO(said(a));
    CHECK(a.problems.size() == 3); // no such function, a number for a text, and nothing where a text is needed
    a = ask("function on_start(self)\n    if true\nend\n", Ask::Check);
    CHECK_FALSE(a.problems.empty());

    a = ask("local function leap(self) end\nfunction on_start(self)\n    le|ap(self)\nend\n", Ask::Place);
    CHECK(a.placeAt == CodePos{0, 15});
    a = ask("function on_start(self)\n    he|lper(self)\nend\nfunction helper(self) end\n", Ask::Place);
    CHECK(a.placeAt == CodePos{3, 9});
    a = ask("scene.fi|nd(\"x\")", Ask::Place);
    CHECK(a.place.empty());
    CHECK(a.doc != "");
}

TEST_CASE("code help: every sample's Lua scripts have nothing underlined as an error") {
    Project p;
    CodeHelp help;
    p.setup.project = AYANA_SAMPLES;
    help.setup(p.setup);
    int scripts = 0;
    for (const auto& e : fs::recursive_directory_iterator(AYANA_SAMPLES)) {
        if (e.path().extension() != ".lua" || e.path().string().find("Library") != std::string::npos) continue;
        CodeQuestion q{.ask = Ask::Check, .language = CodeLanguage::Lua, .file = e.path(), .text = read(e.path())};
        CodeAnswer a = answerOf(help, std::move(q));
        std::erase_if(a.problems, [](const CodeProblem& x) { return !x.error; });
        ++scripts;
        INFO(e.path().string() << "\n" << said(a));
        CHECK(a.problems.empty());
    }
    CHECK(scripts > 50);
}

#if defined(AYANA_TEST_MANAGED)
TEST_CASE("code help: C#") {
    Project p;
    CodeHelp help;
    help.setup(p.setup);
    std::ofstream(p.root / "Assets/Scripts/Coin.cs") << "using Ayana;\n/// <summary>Worth something.</summary>\npublic class Coin : Behaviour\n{\n    public int Worth = 1;\n    /// <summary>Takes it.</summary>\n    public void Take(Entity by, int times = 1) {}\n}\n";
    const auto ask = [&](const char* text, Ask kind) { return answerOf(help, question(CodeLanguage::CSharp, p.root / "Assets/Scripts/A.cs", text, kind)); };
    const std::string head = "using Ayana;\npublic class A : Behaviour\n{\n";
    const auto in = [&](const char* body, Ask kind) { return ask((head + "    public override void OnUpdate(float dt)\n    {\n        " + body + "\n    }\n}\n").c_str(), kind); };

    CodeAnswer a = in("Entity.Po|", Ask::Offers);
    CHECK(help.notice(CodeLanguage::CSharp) == "");
    REQUIRE(offer(a, "Position"));
    CHECK(offer(a, "Position")->doc == "The position in world space.");
    CHECK(offer(a, "Position")->detail == "System.Numerics.Vector3"); // as it has to be written without a using
    a = in("Scene.|", Ask::Offers);
    REQUIRE(offer(a, "Find"));
    CHECK(offer(a, "Find")->call);
    CHECK(offer(a, "Find")->detail.find("string name") != std::string::npos);
    a = in("var c = new Coin(); c.|", Ask::Offers); // another script's
    REQUIRE(offer(a, "Worth"));
    REQUIRE(offer(a, "Take"));
    CHECK(offer(a, "Take")->doc == "Takes it.");
    a = in("var speed = 3; |", Ask::Offers);
    CHECK(offer(a, "speed"));
    CHECK(offer(a, "Scene"));
    CHECK(offer(a, "foreach"));
    a = ask((head + "    On|\n}\n").c_str(), Ask::Offers);
    REQUIRE(offer(a, "OnTriggerEnter"));
    CHECK(offer(a, "OnTriggerEnter")->insert.starts_with("public override void OnTriggerEnter(Entity other)\n{"));

    CHECK(in("float sp|", Ask::Offers).offers.empty()); // a new name

    a = in("new Coin().Take(Entity, |", Ask::Call);
    CHECK(a.title == "void Take(Entity by, int times = 1)");
    CHECK(a.param == 1);
    REQUIRE(a.params.size() == 2);
    CHECK(a.title.substr(static_cast<usize>(a.params[1].first), 13) == "int times = 1");

    a = in("var d = Scene.Fi|nd(\"Door\");", Ask::Hover);
    CHECK(a.title.find("Scene.Find(string name)") != std::string::npos);
    CHECK(a.doc != "");

    a = in("/* \xC3\xA9 */ Nothing();", Ask::Check);
    REQUIRE(a.problems.size() == 1);
    CHECK(a.problems[0].range == CodeRange{{5, 17}, {5, 24}}); // in bytes
    CHECK(a.problems[0].error);
    a = in("Entity.Position += new Vector3(0, dt, 0);", Ask::Check);
    INFO(said(a));
    CHECK(a.problems.size() == 1); // System.Numerics isn't used here

    a = in("new Coin().Ta|ke(Entity);", Ask::Place);
    CHECK(a.place == p.root / "Assets/Scripts/Coin.cs");
    CHECK(a.placeAt == CodePos{6, 16});
    a = in("Scene.Fi|nd(\"x\");", Ask::Place);
    CHECK(a.place.empty());
    CHECK(a.doc != "");
}
#endif

namespace {

void askCpp(Project& p, bool clangd) {
    CodeHelp help;
    help.setup(p.setup);
    const fs::path file = p.root / "Source/A.cpp";
    const auto ask = [&](const std::string& text, Ask kind) { return answerOf(help, question(CodeLanguage::Cpp, file, text, kind)); };
    const std::string head = "#include <ayana/module/Module.h>\nusing namespace ayana::module;\n\nclass A : public Behaviour {\n";
    const auto in = [&](const std::string& body, Ask kind) { return ask(head + "    void onUpdate(float dt) override {\n        " + body + "\n    }\n};\nAYANA_BEHAVIOUR(A);\n", kind); };

    CodeAnswer a = in("entity.po|", Ask::Offers);
    REQUIRE(offer(a, "position"));
    CHECK(offer(a, "position")->doc == "The position in world space.");
    CHECK(offer(a, "position")->call);
    a = in("scene::|", Ask::Offers);
    REQUIRE(offer(a, "find"));
    CHECK(offer(a, "find")->detail.find("name") != std::string::npos);
    CHECK(offer(a, "find")->text() == "find");
    a = ask(head + "    onTr|\n};\n", Ask::Offers);
    REQUIRE(offer(a, "onTriggerEnter"));
    CHECK(offer(a, "onTriggerEnter")->insert == "void onTriggerEnter(Entity other) override {\n\t$0\n}");
    a = in("float speed = 3; sp|", Ask::Offers);
    CHECK(offer(a, "speed"));

    a = in("scene::instantiate(\"Coin\", |", Ask::Call);
    CHECK(a.title.find("instantiate(") != std::string::npos);
    CHECK(a.param == 1);
    CHECK(a.params.size() > 1);
    a = in("auto d = scene::fi|nd(\"Door\");", Ask::Hover);
    CHECK(a.title.find("find(std::string_view name)") != std::string::npos);
    CHECK(a.doc != "");
    a = in("auto d = scene::fi|nd(\"Door\");", Ask::Place);
    CHECK(a.place.filename() == "Api.g.h");
    CHECK(a.placeAt.line > 0);
    a = in("/* \xC3\xA9 */ nothing();", Ask::Check);
    if (!clangd) {
        CHECK(a.problems.empty());
        CHECK(help.notice(CodeLanguage::Cpp) != "");
        return;
    }
    CHECK(help.notice(CodeLanguage::Cpp) == "");
    INFO(said(a));
    REQUIRE(a.problems.size() == 1);
    CHECK(a.problems[0].range == CodeRange{{5, 17}, {5, 24}});
    a = in("auto p = entity.position(); p.y += dt; entity.set_position(p);", Ask::Check);
    INFO(said(a));
    CHECK(a.problems.empty());
}

} // namespace

TEST_CASE("code help: C++ with clangd") {
    Project p;
    if (p.setup.clangd.empty()) {
        MESSAGE("clangd isn't installed: not tested");
        return;
    }
    askCpp(p, true);
}

TEST_CASE("code help: C++ without clangd") {
    Project p;
    p.setup.clangd.clear();
    askCpp(p, false);
}

TEST_CASE("code help: a helper that can't start says so, and asks nothing again and again") {
    Project p;
    p.setup.clangd = "/nowhere/clangd";
    CodeHelp help;
    help.setup(p.setup);
    for (int i = 0; i < 5; ++i) CHECK(answerOf(help, question(CodeLanguage::Cpp, p.root / "Source/A.cpp", "int a;|", Ask::Offers)).offers.empty());
    CHECK(help.notice(CodeLanguage::Cpp) == "The help for C++ couldn't start");
}

TEST_CASE("code help: names of the project's own things, in the texts given to functions") {
    CodeNames names;
    names.objects = {"Door"};
    names.tags = {"Enemy"};
    names.actions = {"jump"};
    names.sounds = {"Audio/coin.wav"};
    names.components = {"Light"};
    const auto at = [&](CodeLanguage language, std::string line) -> const std::vector<std::string>* {
        const usize cursor = line.find('|');
        line.erase(cursor, 1);
        CodeColors colors;
        colors.reset(language);
        const auto place = textPlaceAt({line}, colors, {0, static_cast<int>(cursor)});
        return place ? namesFor(names, *place) : nullptr;
    };
    CHECK(at(CodeLanguage::Lua, "local d = scene.find(\"|\")") == &names.objects);
    CHECK(at(CodeLanguage::CSharp, "var d = Scene.Find(\"Do|\");") == &names.objects);
    CHECK(at(CodeLanguage::Cpp, "auto d = scene::find(\"|\");") == &names.objects);
    CHECK(at(CodeLanguage::Lua, "scene.find_tag(\"|") == &names.tags);
    CHECK(at(CodeLanguage::CSharp, "Scene.FindTag(\"|\")") == &names.tags);
    CHECK(at(CodeLanguage::Lua, "if input.action_pressed('|') then") == &names.actions);
    CHECK(at(CodeLanguage::CSharp, "if (Input.ActionPressed(\"ju|\"))") == &names.actions);
    CHECK(at(CodeLanguage::Cpp, "if (input::action_pressed(\"|\"))") == &names.actions);
    CHECK(at(CodeLanguage::Lua, "audio.play_in(\"Music\", \"|\")") == &names.sounds);
    CHECK(at(CodeLanguage::Lua, "self:add(\"|\")") == &names.components);
    CHECK(at(CodeLanguage::Lua, "scene.find(\"Door\")|") == nullptr);
    CHECK(at(CodeLanguage::Lua, "local s = \"|\"") == nullptr);
    CHECK(at(CodeLanguage::Lua, "-- scene.find(\"|\")") == nullptr);
}

TEST_CASE("code help: what's typed finds names") {
    CHECK(offerScore("position", "pos") > offerScore("local_position", "pos"));
    CHECK(offerScore("OnTriggerEnter", "ote") > 0);
    CHECK(offerScore("find", "xf") == 0);
    CHECK(offerScore("Find", "fi") > offerScore("prefix", "fi"));
    CHECK(paramsIn("scene.find(name: string, map: {a: number, b: number}, f: (x: number) -> ()): Entity?").size() == 3);
    CHECK(paramsIn("f()").empty());
}
