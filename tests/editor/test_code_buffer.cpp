// The code editor's text (TODO 8.1, D-418): typing, cursors, undo, finding, and what's colored, in every language alike.
#include "../code/CodeBuffer.h"

#include <doctest/doctest.h>

#include <ostream> // doctest writes string views with it, and MSVC wants it whole
#include <random>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
using Step = CodeBuffer::Step;

namespace {

CodeBuffer made(std::string_view text, CodeLanguage l = CodeLanguage::Plain) {
    CodeBuffer b;
    b.open(text, l);
    return b;
}
void typeAll(CodeBuffer& b, std::string_view keys) { // as someone would, letter by letter
    for (const char c : keys) {
        if (c == '\n') b.newLine();
        else b.type(std::string_view(&c, 1));
    }
}
// "local:K x = 1:N"
std::string colorsOf(CodeLanguage l, std::string_view line, CodeState* state = nullptr) {
    CodeState own;
    std::string out;
    constexpr std::string_view letters = " KCTFSNO#";
    for (const CodeSpan& s : colorLine(l, line, state ? *state : own)) {
        if (!out.empty()) out += ' ';
        out += std::string(line.substr(static_cast<usize>(s.from), static_cast<usize>(s.to - s.from))) + ":" + letters[static_cast<usize>(s.token)];
    }
    return out;
}

} // namespace

TEST_CASE("code buffer: a file is written back as it was") {
    for (const std::string_view file : {"", "a", "a\n", "a\r\nb\r\n", "\xEF\xBB\xBF" "using Ayana;\r\n\r\n", "\n\n\n", "é\nü"}) CHECK(made(file).file() == file);
    CodeBuffer b = made("a\r\nb\r\n");
    b.setCursor({0, 1});
    b.newLine();
    CHECK(b.file() == "a\r\n\r\nb\r\n");
}

TEST_CASE("code buffer: typing, and undo by words") {
    CodeBuffer b = made("");
    typeAll(b, "one two");
    CHECK(b.file() == "one two");
    CHECK(b.dirty());
    b.undo();
    CHECK(b.file() == "one ");
    b.undo();
    CHECK(b.file().empty());
    CHECK_FALSE(b.dirty());
    b.redo();
    b.redo();
    CHECK(b.file() == "one two");
    b.setSaved();
    typeAll(b, "x");
    b.undo();
    CHECK(b.file() == "one two"); // what was saved is a step of its own
    CHECK_FALSE(b.dirty());
}

TEST_CASE("code buffer: blocks are written in the shape each language has") {
    CodeBuffer lua = made("", CodeLanguage::Lua);
    typeAll(lua, "function on_update(dt)\nif dt > 0 then\nx = 1\nelse\ny = 2\nend\nend");
    CHECK(lua.file() == "function on_update(dt)\n    if dt > 0 then\n        x = 1\n    else\n        y = 2\n    end\nend");

    CodeBuffer sharp = made("", CodeLanguage::CSharp);
    typeAll(sharp, "class Coin\n{\nvoid A()\n{\nB(1");
    CHECK(sharp.file() == "class Coin\n{\n    void A()\n    {\n        B(1)\n    }\n}");

    CodeBuffer cpp = made("", CodeLanguage::Cpp);
    typeAll(cpp, "struct Coin {\nint a = f(\"x\");\nvoid b() {\nreturn;");
    CHECK(cpp.file() == "struct Coin {\n    int a = f(\"x\");\n    void b() {\n        return;\n    }\n}");
}

TEST_CASE("code buffer: brackets and quotes") {
    CodeBuffer b = made("", CodeLanguage::CSharp);
    typeAll(b, "f(");
    CHECK(b.file() == "f()");
    typeAll(b, ")"); // steps over the one that's there
    CHECK(b.file() == "f()");
    CHECK(b.main().head == CodePos{0, 3});
    b.setCursor({0, 2});
    b.erase(Step::Letter, true); // both go
    CHECK(b.file() == "f");
    b = made("name", CodeLanguage::Cpp);
    b.selectAll();
    b.type("\"");
    CHECK(b.file() == "\"name\"");
    CHECK(b.text(b.main().range()) == "name");
    b = made("don", CodeLanguage::Lua);
    b.setCursor({0, 3});
    b.type("'");
    CHECK(b.file() == "don'");
    b = made("f(a[1], \")\") {\n}", CodeLanguage::Cpp);
    b.setCursor({0, 1});
    REQUIRE(b.brackets());
    CHECK(b.brackets()->second == CodePos{0, 11}); // not the one in the text
    b.setCursor({1, 1});
    REQUIRE(b.brackets());
    CHECK(b.brackets()->second == CodePos{0, 13});
}

TEST_CASE("code buffer: more than one cursor") {
    CodeBuffer b = made("speed = 1\nx = speed\nspeed()\n");
    b.setCursor({0, 2});
    b.selectNext();
    CHECK(b.text(b.main().range()) == "speed");
    b.selectNext();
    b.selectNext();
    b.selectNext(); // there's no fourth
    REQUIRE(b.cursors().size() == 3);
    typeAll(b, "pace");
    CHECK(b.file() == "pace = 1\nx = pace\npace()\n");
    b.undo();
    CHECK(b.file() == "speed = 1\nx = speed\nspeed()\n");
    CHECK(b.cursors().size() == 3);
    b.oneCursor();
    CHECK(b.cursors().size() == 1);

    b = made("aa bb\naa bb");
    b.setCursor({0, 2});
    b.addCursor({0, 5});
    b.addCursor({1, 2});
    b.newLine(); // each moves the ones after it
    b.type("x");
    CHECK(b.file() == "aa\nx bb\nx\naa\nx bb");
    b.undo();
    b.undo();
    b.paste("1\n2\n3\n");
    CHECK(b.file() == "aa1 bb2\naa3 bb");
    b = made("ab");
    b.setCursor({0, 1});
    b.addCursor({0, 1});
    CHECK(b.cursors().size() == 1);
}

TEST_CASE("code buffer: moving about") {
    CodeBuffer b = made("\tfoo.bar(é)\nx\n    long line", CodeLanguage::Cpp);
    b.move(Step::File, false, false);
    CHECK(b.main().head == CodePos{2, 13});
    b.move(Step::Line, true, false);
    CHECK(b.main().head == CodePos{1, 1});
    b.move(Step::Line, true, false); // back over the letter it was over, though the line between is short
    CHECK(b.main().head == CodePos{0, 11});
    b.move(Step::Letter, true, false);
    CHECK(b.main().head == CodePos{0, 9}); // the é is two bytes and one step
    b.move(Step::Word, true, false);
    CHECK(b.main().head == CodePos{0, 8});
    b.move(Step::Word, true, true);
    CHECK(b.text(b.main().range()) == "bar");
    b.home(false);
    CHECK(b.main().head == CodePos{0, 1});
    b.home(false);
    CHECK(b.main().head == CodePos{0, 0});
}

TEST_CASE("code buffer: whole lines") {
    CodeBuffer b = made("a\nb\nc\nd");
    b.select({{1, 0}, {2, 1}});
    b.moveLines(true);
    CHECK(b.file() == "b\nc\na\nd");
    b.moveLines(true); // no further
    CHECK(b.file() == "b\nc\na\nd");
    b.moveLines(false);
    b.moveLines(false);
    CHECK(b.file() == "a\nd\nb\nc");
    b.copyLines();
    CHECK(b.file() == "a\nd\nb\nc\nb\nc");
    CHECK(b.main().range() == CodeRange{{4, 0}, {5, 1}});
    b.deleteLines();
    CHECK(b.file() == "a\nd\nb\nc");
    b.setCursor({0, 1});
    CHECK(b.cut() == "a\n");
    CHECK(b.file() == "d\nb\nc");

    for (const auto& [l, mark] : {std::pair{CodeLanguage::Lua, "-- "}, {CodeLanguage::CSharp, "// "}, {CodeLanguage::Cpp, "// "}}) {
        const std::string text = "a\n    b\n\n  c", m = mark;
        b = made(text, l);
        b.selectAll();
        b.toggleComment();
        CHECK(b.file() == m + "a\n" + m + "    b\n\n" + m + "  c");
        b.toggleComment();
        CHECK(b.file() == text);
    }
    b = made("if\n    a\n\n    b\nend", CodeLanguage::Lua);
    b.select({{1, 0}, {4, 0}});
    b.tab(false);
    CHECK(b.file() == "if\n        a\n\n        b\nend");
    b.tab(true);
    b.tab(true);
    CHECK(b.file() == "if\na\n\nb\nend");
    CHECK(made("a\n    b\n        c\n    d\ne").foldEnd(0) == 3);
}

TEST_CASE("code buffer: finding and replacing") {
    CodeBuffer b = made("Coin coin coins\ncoin");
    CHECK(b.findAll({"coin", false, false}).size() == 4);
    CHECK(b.findAll({"coin", true, false}).size() == 3);
    CHECK(b.findAll({"coin", false, true}).size() == 3);
    CHECK(b.findAll({"coins\ncoin", true, false}).size() == 1);
    CHECK(b.replaceEvery({"coin", true, true}, "gem") == 2);
    CHECK(b.file() == "Coin gem coins\ngem");
    b.undo();
    CHECK(b.file() == "Coin coin coins\ncoin");
}

TEST_CASE("code buffer: changed on disk by something else") {
    CodeBuffer b = made("a\nb\nc\nd\n");
    b.setCursor({3, 1});
    b.replaceAll("a\nx\ny\nc\nd\n");
    CHECK(b.file() == "a\nx\ny\nc\nd\n");
    CHECK(b.main().head == CodePos{4, 1}); // still behind the d
    b.undo();
    CHECK(b.file() == "a\nb\nc\nd\n");
    for (const std::string_view to : {"", "a", "a\nb\nc\nd\ne", "a\nb", "z\na\nb\nc\nd\n", "a\nb\nc\nd"}) {
        CodeBuffer c = made("a\nb\nc\nd\n");
        c.replaceAll(to);
        CHECK(c.file() == to);
        c.undo();
        CHECK(c.file() == "a\nb\nc\nd\n");
    }
}

TEST_CASE("code buffer: anything done can be undone") {
    std::mt19937 random(7);
    const auto pick = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    for (const CodeLanguage l : {CodeLanguage::Lua, CodeLanguage::CSharp, CodeLanguage::Cpp}) {
        const std::string start = "if (a) {\n    b(\"é\")\n\tc\n}\n\nend";
        CodeBuffer b = made(start, l);
        CodeColors colors;
        colors.reset(l);
        for (int i = 0; i < 3000; ++i) {
            const CodePos p = b.clamp({pick(static_cast<int>(b.lines().size())), pick(20)});
            switch (pick(16)) {
            case 0: b.setCursor(p); break;
            case 1: b.addCursor(p); break;
            case 2: b.setCursor(p, true); break;
            case 3: b.newLine(); break;
            case 4: b.erase(static_cast<Step>(pick(3)), pick(2) == 0); break;
            case 5: b.tab(pick(2) == 0); break;
            case 6: b.toggleComment(); break;
            case 7: b.moveLines(pick(2) == 0); break;
            case 8: if (b.lines().size() < 60) b.copyLines(); break;
            case 9: b.deleteLines(); break;
            case 10: b.undo(); break;
            case 11: b.redo(); break;
            case 12: b.selectNext(); break;
            case 13: b.move(static_cast<Step>(pick(5)), pick(2) == 0, pick(2) == 0); break;
            case 14: b.paste("x\n  é"); break;
            default: b.type(std::string_view("({\"'})e d").substr(static_cast<usize>(pick(10)), 1)); break;
            }
            for (const CodeCursor& c : b.cursors()) REQUIRE((b.clamp(c.head) == c.head && b.clamp(c.anchor) == c.anchor));
            if (const auto line = b.takeChanged()) colors.changed(*line);
            if (i % 50 == 0) { // the colors kept along the way are those of the whole text
                CodeColors fresh;
                fresh.reset(l);
                for (int n = 0; n < static_cast<int>(b.lines().size()); ++n) REQUIRE(colors.of(b.lines(), n) == fresh.of(b.lines(), n));
            }
        }
        while (b.undo()) {}
        CHECK(b.file() == start);
        const std::string first = b.file();
        while (b.redo()) {}
        while (b.undo()) {}
        CHECK(b.file() == first);
    }
}

TEST_CASE("code colors: Lua, C# and C++") {
    using L = CodeLanguage;
    CHECK(colorsOf(L::Lua, "local x = 1.5 -- note") == "local:K 1.5:N -- note:O");
    CHECK(colorsOf(L::Lua, "for i = 1, #list do print(\"a\\\"b\") end") == "for:K 1:N do:K print:F \"a\\\"b\":S end:K");
    CHECK(colorsOf(L::Lua, "self.speed = nil") == "self:C nil:C");
    CHECK(colorsOf(L::Lua, "string.format(`{x} {f(\"a\")}`)") == "format:F `{x} {f(\"a\")}`:S");
    CodeState state;
    CHECK(colorsOf(L::Lua, "--[[ a", &state) == "--[[ a:O");
    CHECK(colorsOf(L::Lua, "b ]] end", &state) == "b ]]:O end:K");
    CHECK(colorsOf(L::Lua, "s = [==[ ]] ]==] .. 1") == "[==[ ]] ]==]:S 1:N");

    CHECK(colorsOf(L::CSharp, "public float Speed = 0x1F;") == "public:K float:T 0x1F:N");
    CHECK(colorsOf(L::CSharp, "using Ayana;") == "using:K Ayana:T");
    CHECK(colorsOf(L::CSharp, "class Coin : Behaviour") == "class:K Coin:T Behaviour:T");
    CHECK(colorsOf(L::CSharp, "Entity Slash = Entity.None; Row = Down;") == "Entity:T Entity:T");
    CHECK(colorsOf(L::CSharp, "Print($\"a {F(\"b\")} {{\");") == "Print:F $\"a {F(\"b\")} {{\":S");
    CHECK(colorsOf(L::CSharp, "var s = @\"c:\\\"; // x") == "var:K @\"c:\\\":S // x:O");
    state = {};
    CHECK(colorsOf(L::CSharp, "x = \"\"\"", &state) == "\"\"\":S");
    CHECK(colorsOf(L::CSharp, " \"a\"", &state) == " \"a\":S");
    CHECK(colorsOf(L::CSharp, "\"\"\";", &state) == "\"\"\":S");

    CHECK(colorsOf(L::Cpp, "#include <ayana/module/Module.h>") == "#include:# <ayana/module/Module.h>:S");
    CHECK(colorsOf(L::Cpp, "auto n = 1'000 + e.position(); /* a */ int b;") == "auto:K 1'000:N position:F /* a */:O int:T");
    CHECK(colorsOf(L::Cpp, "auto s = R\"x( \")\" )x\";") == "auto:K R\"x( \")\" )x\":S");
    CHECK(colorsOf(L::Json, "{\"a\": true, \"b\": \"c\"}") == "\"a\":T true:C \"b\":T \"c\":S");
    CHECK(codeLanguageOf("a/Coin.CS") == L::CSharp);
    CHECK(codeLanguageOf("notes.txt") == L::Plain);
}
