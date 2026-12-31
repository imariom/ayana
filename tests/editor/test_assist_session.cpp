// One Assist conversation (M3-B1, D-195, D-199): the session loop with the mock provider and with a scripted fake:
// tool calls run, a Proposal becomes a card, Accept and Reject reach the model, Stop cancels, the round limit holds.

#include "assist/AssistSession.h"
#include "assist/MockProvider.h"
#include "assist/ScriptHelp.h"

#include <doctest/doctest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
using assist::Block;
using assist::Entry;
using assist::Json;
using assist::ProviderEvent;
using assist::Turn;

namespace {

scene::EntityId named(const scene::Scene& s, const std::string& name) {
    for (const scene::EntityId e : s.all())
        if (s.name(e) == name) return e;
    return scene::kNoEntity;
}

// Plays back one list of events per request and keeps what it was sent.
class ScriptedProvider final : public assist::IAIProvider {
public:
    std::vector<std::vector<ProviderEvent>> script; // one per request, in order
    std::vector<assist::ProviderRequest> requests;
    int cancels = 0;

    std::string name() const override { return "Scripted"; }
    std::string model() const override { return {}; }
    bool sendsProjectData() const override { return false; }
    void start(const assist::ProviderRequest& r) override {
        requests.push_back(r);
        m_out = requests.size() <= script.size() ? script[requests.size() - 1] : script.back();
        m_busy = true;
    }
    void cancel() override {
        ++cancels;
        m_out.clear();
        m_busy = false;
    }
    bool busy() const override { return m_busy; }
    std::vector<ProviderEvent> poll() override {
        m_busy = false;
        return std::exchange(m_out, {});
    }

private:
    std::vector<ProviderEvent> m_out;
    bool m_busy = false;
};

ProviderEvent text(std::string s) { return {ProviderEvent::Kind::Text, std::move(s), {}, ProviderEvent::Stop::EndTurn}; }
ProviderEvent done(ProviderEvent::Stop stop = ProviderEvent::Stop::EndTurn) { return {ProviderEvent::Kind::Done, {}, {}, stop}; }
ProviderEvent error(std::string s) { return {ProviderEvent::Kind::Error, std::move(s), {}, ProviderEvent::Stop::EndTurn}; }
ProviderEvent toolCall(std::string id, std::string tool, Json input) {
    ProviderEvent e{ProviderEvent::Kind::ToolCall, {}, {}, ProviderEvent::Stop::EndTurn};
    e.call.kind = Block::Kind::ToolCall;
    e.call.callId = std::move(id);
    e.call.tool = std::move(tool);
    e.call.input = std::move(input);
    return e;
}

const Json kCrate = Json::parse(R"({"title": "Create Crate", "operations": [
    {"op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0], "as": "crate"}]})");

struct Fixture {
    scene::Scene scene{"Test"};
    int applied = 0;
    std::string applyError;                                   // non-empty: apply fails with it
    std::function<void(assist::ToolResult)> runAnswer;        // the last run tool's answer, held for later
    std::string ranTool;
    std::unique_ptr<assist::AssistSession> session;

    assist::AssistSession::Env env(bool withRun = true) {
        assist::AssistSession::Env e{
            [this] {
                assist::ToolContext ctx;
                ctx.scene = &scene;
                return ctx;
            },
            [this](const assist::Proposal& p) { return assist::check(p, scene, nullptr); },
            [this](const assist::Proposal& p) { return assist::describe(p, scene); },
            [this](const assist::Proposal& p) {
                if (!applyError.empty()) return assist::ApplyResult{applyError, {}};
                ++applied;
                assist::SceneExecutor executor(scene, nullptr);
                return assist::apply(p, scene, executor);
            },
            {},
        };
        if (withRun)
            e.run = [this](const assist::Tool& tool, const Json&, std::function<void(assist::ToolResult)> answer) {
                ranTool = tool.name;
                runAnswer = std::move(answer);
            };
        return e;
    }

    Fixture() { scene.create("Player"); }

    assist::MockProvider& useMock(usize eventsPerPoll = 0) {
        auto p = std::make_unique<assist::MockProvider>(eventsPerPoll);
        auto& ref = *p;
        session = std::make_unique<assist::AssistSession>(env(), std::move(p));
        return ref;
    }
    ScriptedProvider& useScript(std::vector<std::vector<ProviderEvent>> script, bool withRun = true) {
        auto p = std::make_unique<ScriptedProvider>();
        p->script = std::move(script);
        auto& ref = *p;
        session = std::make_unique<assist::AssistSession>(env(withRun), std::move(p));
        return ref;
    }

    // Updates until the session waits for nothing but the user (or a run tool), at most `frames` times.
    void settle(int frames = 200) {
        for (int i = 0; i < frames && session->busy() && !session->waitingForCards() && !runAnswer; ++i)
            session->update();
    }

    std::vector<Entry::Kind> kinds() const {
        std::vector<Entry::Kind> out;
        for (const Entry& e : session->entries()) out.push_back(e.kind);
        return out;
    }
    std::vector<Turn::Role> roles() const {
        std::vector<Turn::Role> out;
        for (const Turn& t : session->turns()) out.push_back(t.role);
        return out;
    }
};

using K = Entry::Kind;
using R = Turn::Role;

} // namespace

TEST_CASE("assist session: the mock's Crate request reads the scene, shows a card, and Accept applies it") {
    Fixture f;
    auto& mock = f.useMock(3); // streams a few events a frame
    CHECK(f.session->submit("Create a cube called Crate at (2, 0, 0)"));
    CHECK(f.session->busy());
    CHECK_FALSE(f.session->submit("again")); // one request at a time
    f.settle();

    REQUIRE(f.session->waitingForCards());
    REQUIRE(f.session->cards().size() == 1);
    const assist::AssistCard& card = f.session->cards().front();
    CHECK(card.proposal.title == "Create Crate");
    CHECK_FALSE(card.summary.empty());
    CHECK(named(f.scene, "Crate") == scene::kNoEntity); // nothing changed yet
    CHECK(f.kinds() == std::vector{K::User, K::Reply, K::ToolLine, K::Reply, K::ToolLine, K::Card});
    CHECK(f.session->entries()[1].text == "I'll look at the scene first.");
    CHECK(f.session->entries()[2].text == "Scene hierarchy");
    CHECK(f.session->entries()[4].text == "Propose a change");

    // Every request carries the same system prompt and all the tools.
    REQUIRE(mock.requests().size() == 2);
    CHECK(mock.requests()[0].system == assist::AssistSession::systemPrompt());
    CHECK(mock.requests()[0].tools.size() == assist::tools().size());

    const u64 id = card.id; // accepting removes the card
    CHECK(f.session->accept(id));
    CHECK_FALSE(f.session->accept(id)); // decided already
    f.settle();
    CHECK_FALSE(f.session->busy());
    CHECK(f.applied == 1);
    const scene::EntityId crate = named(f.scene, "Crate");
    REQUIRE(crate != scene::kNoEntity);
    CHECK(f.scene.transform(crate).position.x == 2.0f);
    CHECK(f.session->entries()[5].outcome == "Accepted");
    CHECK(f.session->entries().back().kind == K::Reply);
    CHECK(f.session->entries().back().text.find("Edit > Undo") != std::string::npos);

    // The history the providers send: request, call, result, call, result, answer.
    CHECK(f.roles() == std::vector{R::User, R::Assistant, R::ToolResults, R::Assistant, R::ToolResults, R::Assistant});
    const Turn& calls = f.session->turns()[3];
    REQUIRE(calls.blocks.size() == 2);
    CHECK(calls.blocks[1].kind == Block::Kind::ToolCall);
    const Block& result = f.session->turns()[4].blocks.at(0);
    CHECK(result.callId == calls.blocks[1].callId);
    CHECK_FALSE(result.isError);
    const Json outcome = Json::parse(result.text);
    CHECK(outcome["accepted"] == true);
    CHECK(outcome["created"]["crate"] == f.scene.guid(crate).toString());
}

TEST_CASE("assist session: Reject leaves the scene alone and the model hears the note") {
    Fixture f;
    f.useMock();
    f.session->submit("Create a cube called Crate at (2, 0, 0)");
    f.settle();
    REQUIRE(f.session->cards().size() == 1);
    CHECK(f.session->reject(f.session->cards().front().id, "Make it a sphere"));
    f.settle();
    CHECK_FALSE(f.session->busy());
    CHECK(f.applied == 0);
    CHECK(named(f.scene, "Crate") == scene::kNoEntity);
    const Json outcome = Json::parse(f.session->turns()[4].blocks.at(0).text);
    CHECK(outcome["accepted"] == false);
    CHECK(outcome["note"] == "Make it a sphere");
    CHECK(f.session->entries().back().text.find("What would you like instead") != std::string::npos);
}

TEST_CASE("assist session: the mock's other examples are captioned text; unknown requests get the fallback") {
    Fixture f;
    f.useMock();
    for (const char* prompt : {"Add a flickering torch light", "Why isn't my player jumping?",
                               "Write a script that collects coins"}) {
        CHECK(f.session->submit(prompt));
        f.settle();
        CHECK_FALSE(f.session->busy());
        CHECK(f.session->entries().back().kind == K::Reply);
        CHECK(f.session->entries().back().text.starts_with("Example answer"));
    }
    CHECK(f.session->cards().empty());
    f.session->submit("Make me a whole game");
    f.settle();
    CHECK(f.session->entries().back().text.find("mock provider") != std::string::npos);
    CHECK_FALSE(f.session->submit("   ")); // nothing to send
}

TEST_CASE("assist session: bad tool calls go back to the model as errors") {
    Fixture f;
    auto& p = f.useScript({
        {toolCall("a", "no_such_tool", Json::object()), toolCall("b", "get_entity", Json::object()),
         toolCall("c", "propose", Json{{"title", "Broken"}}),
         toolCall("d", "propose", Json::parse(R"({"title": "Gone", "operations": [{"op": "destroy", "target": "Nobody"}]})")),
         done(ProviderEvent::Stop::ToolUse)},
        {text("Sorry."), done()},
    });
    f.session->submit("do things");
    f.settle();
    CHECK_FALSE(f.session->busy());
    CHECK(f.session->cards().empty());
    REQUIRE(p.requests.size() == 2);
    const Turn& results = p.requests[1].turns.back();
    REQUIRE(results.role == R::ToolResults);
    REQUIRE(results.blocks.size() == 4);
    for (const Block& b : results.blocks) CHECK(b.isError);
    CHECK(results.blocks[0].callId == "a");
    CHECK(results.blocks[0].text.find("no tool called 'no_such_tool'") != std::string::npos);
    CHECK(results.blocks[3].callId == "d");
}

TEST_CASE("assist session: the round limit stops a model that never ends") {
    Fixture f;
    auto& p = f.useScript({{toolCall("x", "get_scene", Json::object()), done(ProviderEvent::Stop::ToolUse)}});
    f.session->submit("loop forever");
    f.settle(1000);
    CHECK_FALSE(f.session->busy());
    CHECK(p.requests.size() == static_cast<usize>(assist::kMaxRounds));
    CHECK(f.session->entries().back().kind == K::Notice);
    CHECK(f.session->entries().back().text.find("Stopped after 20 steps") != std::string::npos);
    CHECK(f.roles().back() == R::ToolResults);
}

TEST_CASE("assist session: Stop with a card waiting; a later decision reaches the next request") {
    Fixture f;
    auto& p = f.useScript({{toolCall("c", "propose", kCrate), done(ProviderEvent::Stop::ToolUse)}, {text("Noted."), done()}});
    f.session->submit("make a crate");
    f.settle();
    REQUIRE(f.session->waitingForCards());
    f.session->stop();
    CHECK_FALSE(f.session->busy());
    CHECK(f.session->entries().back().text == "Stopped.");
    REQUIRE(f.session->cards().size() == 1); // the card stays
    CHECK(f.session->turns().back().blocks.at(0).isError); // the call still got its result
    CHECK(p.requests.size() == 1);

    CHECK(f.session->accept(f.session->cards().front().id));
    CHECK(f.applied == 1);
    CHECK_FALSE(f.session->busy()); // nothing is sent until the next request
    CHECK(p.requests.size() == 1);

    f.session->submit("thanks");
    f.settle();
    REQUIRE(p.requests.size() == 2);
    const Turn& user = p.requests[1].turns.back();
    REQUIRE(user.blocks.size() == 2);
    CHECK(user.blocks[0].text.find("accepted the proposal \"Create Crate\"") != std::string::npos);
    CHECK(user.blocks[1].text == "thanks");
}

TEST_CASE("assist session: Stop while streaming keeps the text and the history valid") {
    Fixture f;
    auto& p = f.useScript({{text("Half a")}, {text("Hi."), done()}});
    f.session->submit("hello");
    f.session->update();
    f.session->stop();
    CHECK(p.cancels == 1);
    CHECK(f.roles() == std::vector{R::User, R::Assistant});
    CHECK(f.session->turns().back().blocks.at(0).text == "Half a");

    // Stopped before any reply: a marker keeps the turns alternating.
    f.session->submit("again");
    f.session->stop();
    CHECK(f.roles() == std::vector{R::User, R::Assistant, R::User, R::Assistant});
    CHECK(f.session->turns().back().blocks.at(0).text.starts_with("[No reply"));
}

TEST_CASE("assist session: run tools answer later; a late answer after Stop is dropped") {
    Fixture f;
    auto& p = f.useScript({{toolCall("r", "play", Json::object()), done(ProviderEvent::Stop::ToolUse)},
                           {text("Playing."), done()},
                           {toolCall("r2", "play", Json::object()), done(ProviderEvent::Stop::ToolUse)}});
    f.session->submit("play it");
    f.settle();
    CHECK(f.ranTool == "play");
    CHECK(f.session->busy());
    CHECK_FALSE(f.session->waitingForCards());
    auto answer = std::exchange(f.runAnswer, {});
    answer({Json{{"playing", true}}, {}});
    f.settle();
    CHECK_FALSE(f.session->busy());
    REQUIRE(p.requests.size() == 2);
    CHECK(p.requests[1].turns.back().blocks.at(0).text == R"({"playing":true})");
    answer({{}, "twice"}); // answering twice changes nothing
    CHECK(p.requests.size() == 2);

    f.session->submit("play again");
    f.settle();
    auto late = std::exchange(f.runAnswer, {});
    f.session->stop();
    late({Json{{"playing", true}}, {}});
    CHECK_FALSE(f.session->busy());
    CHECK(p.requests.size() == 3);
}

TEST_CASE("assist session: without a runner run tools say they aren't available") {
    Fixture f;
    auto& p = f.useScript({{toolCall("r", "play", Json::object()), done(ProviderEvent::Stop::ToolUse)}, {text("OK."), done()}},
                          false);
    f.session->submit("play it");
    f.settle();
    REQUIRE(p.requests.size() == 2);
    const Block& result = p.requests[1].turns.back().blocks.at(0);
    CHECK(result.isError);
    CHECK(result.text.find("isn't available here") != std::string::npos);
}

TEST_CASE("assist session: a provider error, a refusal and a cut-off reply") {
    Fixture f;
    f.useScript({{text("Thinking"), error("The API key is wrong.")}});
    f.session->submit("hello");
    f.settle();
    CHECK_FALSE(f.session->busy());
    CHECK(f.kinds() == std::vector{K::User, K::Reply, K::Error});
    CHECK(f.roles() == std::vector{R::User, R::Assistant});

    // A cut-off reply's tool calls don't run.
    auto& p = f.useScript({{text("Let me"), toolCall("x", "get_scene", Json::object()), done(ProviderEvent::Stop::MaxTokens)}});
    f.session->submit("hello");
    f.settle();
    CHECK_FALSE(f.session->busy());
    CHECK(p.requests.size() == 1);
    CHECK(f.session->entries().back().text.find("cut off") != std::string::npos);
    REQUIRE(f.session->turns().back().blocks.size() == 1);

    f.useScript({{done(ProviderEvent::Stop::Refusal)}});
    f.session->submit("hello");
    f.settle();
    CHECK(f.session->entries().back().text == "The model declined this request.");
}

TEST_CASE("assist session: a failed apply tells the model; Clear forgets everything") {
    Fixture f;
    f.applyError = "the scene changed";
    auto& p = f.useScript({{toolCall("c", "propose", kCrate), done(ProviderEvent::Stop::ToolUse)}, {text("Hm."), done()}});
    f.session->submit("make a crate");
    f.settle();
    REQUIRE(f.session->cards().size() == 1);
    CHECK(f.session->accept(f.session->cards().front().id));
    f.settle();
    REQUIRE(p.requests.size() == 2);
    const Block& result = p.requests[1].turns.back().blocks.at(0);
    CHECK(result.isError);
    CHECK(result.text.find("couldn't be applied (nothing changed): the scene changed") != std::string::npos);

    f.session->clear();
    CHECK(f.session->entries().empty());
    CHECK(f.session->turns().empty());
    CHECK(f.session->cards().empty());
    CHECK_FALSE(f.session->busy());
}

// --- Scripts, from the Code panel (TODO 8.4, D-424) ---

TEST_CASE("assist: the mock explains and mends a line in every language") {
    struct One {
        CodeLanguage language;
        std::string file, text, note;
    };
    for (const One& one : {One{CodeLanguage::Lua, "Assets/a.lua", "if a then\n    b()\nend\nif c then\n    b()\nend\n", "    -- b()"},
                           One{CodeLanguage::CSharp, "Assets/A.cs", "void A() {\n    B();\n}\nvoid C() {\n    B();\n}\n", "    // B();"},
                           One{CodeLanguage::Cpp, "Source/a.cpp", "void a() {\n    b();\n}\nvoid c() {\n    b();\n}\n", "    // b();"}}) {
        CAPTURE(one.file);
        assist::ScriptQuestion q{assist::ScriptQuestion::Ask::Fix, one.file, one.language, 5, "b is nowhere", {}, one.text};
        Fixture f;
        f.useMock();
        std::string text = one.text;
        auto env = f.env();
        env.check = [&](const assist::Proposal& p) { return assist::check(p, f.scene, nullptr, [&](const std::string&) { return std::optional<std::string>(text); }); };
        env.apply = [&](const assist::Proposal& p) { return assist::ApplyResult{assist::editText(text, p.operations[0].from, p.operations[0].to), {}}; };
        f.session = std::make_unique<assist::AssistSession>(env, std::make_unique<assist::MockProvider>());

        REQUIRE(f.session->submit(assist::requestText(q), assist::attachedText(q)));
        CHECK(f.session->entries().front().text == "Fix line 5 of " + one.file + ": b is nowhere"); // the script itself isn't shown
        f.settle();
        REQUIRE(f.session->cards().size() == 1);
        CHECK(text == one.text); // nothing changes before it's accepted
        CHECK(f.session->accept(f.session->cards().front().id));
        f.settle();
        std::string mended = one.text;
        mended.replace(mended.rfind(one.note.substr(0, 4) + one.note.substr(7)), one.note.size() - 3, one.note); // the second of the two
        CHECK(text == mended);

        q.ask = assist::ScriptQuestion::Ask::Explain;
        REQUIRE(f.session->submit(assist::requestText(q), assist::attachedText(q)));
        f.settle();
        CHECK(f.session->entries().back().text.find("b is nowhere") != std::string::npos);
        CHECK(f.session->cards().empty());
    }
}

TEST_CASE("assist: of a very long script, the part around the line goes") {
    std::string text;
    for (int i = 1; i <= 20000; ++i) text += "line " + std::to_string(i) + "\n";
    const std::string sent = assist::attachedText({assist::ScriptQuestion::Ask::Explain, "Assets/long.lua", CodeLanguage::Lua, 9000, {}, {}, text});
    CHECK(sent.size() < 61000);
    CHECK(sent.find("Lines 8700 to 9300 of 20001") != std::string::npos);
    CHECK(sent.find("\nline 9300\n") != std::string::npos);
    CHECK(sent.find("line 9301") == std::string::npos);
}
