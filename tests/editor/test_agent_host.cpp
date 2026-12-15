// The editor's side of agents' calls (M3-B0, D-164, D-165, D-167): the allow prompt's state, Proposals waiting for
// Accept or Reject, and the per-machine settings file.

#include "assist/AgentHost.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;
namespace fs = std::filesystem;

namespace {

struct Fixture {
    scene::Scene scene{"Test"};
    assist::AgentHost host{{
        [this] {
            assist::ToolContext ctx;
            ctx.scene = &scene;
            return ctx;
        },
        [this](const assist::Proposal& p) { return assist::check(p, scene, nullptr); },
        [this](const assist::Proposal& p) { return assist::describe(p, scene); },
    }};
    assist::McpClient claude{"claude-code", "Claude Code", "2.0"};

    Fixture() { scene.create("Player"); }

    // Calls a tool; the result, if it was answered (now or by the time `then` ran).
    std::optional<assist::ToolResult> call(const std::string& name, const Json& args, std::optional<assist::ToolResult>& out,
                                           const assist::McpClient* client = nullptr) {
        host.callTool(*assist::findTool(name), args, client ? *client : claude,
                      [&out](assist::ToolResult r) { out = std::move(r); });
        return out;
    }
};

const Json kCrate = Json::parse(R"({"title": "Add a crate", "operations": [
    {"op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0], "as": "crate"}]})");

} // namespace

TEST_CASE("agent host: a new agent waits for Allow; Deny refuses it for the session") {
    Fixture f;
    std::optional<assist::ToolResult> first, second;
    f.call("get_scene", Json::object(), first);
    f.call("get_selection", Json::object(), second);
    CHECK_FALSE(first);
    REQUIRE(f.host.asking());
    CHECK(f.host.asking()->display() == "Claude Code");

    f.host.answer(true);
    CHECK_FALSE(f.host.asking());
    REQUIRE(first);
    CHECK(first->error.empty());
    REQUIRE(second);
    CHECK(f.host.allowed() == std::vector<std::string>{"claude-code"});
    std::optional<assist::ToolResult> now;
    CHECK(f.call("get_scene", Json::object(), now)); // allowed: answered at once

    const assist::McpClient other{"other-agent", "", ""};
    std::optional<assist::ToolResult> denied, again;
    f.call("get_scene", Json::object(), denied, &other);
    REQUIRE(f.host.asking());
    CHECK(f.host.asking()->display() == "other-agent");
    f.host.answer(false);
    REQUIRE(denied);
    CHECK(denied->error.find("didn't allow other-agent") != std::string::npos);
    REQUIRE(f.call("get_scene", Json::object(), again, &other)); // no second prompt
    CHECK_FALSE(again->error.empty());
    CHECK_FALSE(f.host.asking());
}

TEST_CASE("agent host: propose checks first, then waits for Accept or Reject") {
    Fixture f;
    f.host.setAllowed({"claude-code"});

    std::optional<assist::ToolResult> bad;
    REQUIRE(f.call("propose", Json::parse(R"({"operations": [{"op": "rename", "target": "$nobody", "name": "X"}]})"), bad));
    CHECK_FALSE(bad->error.empty()); // checked before any card shows
    CHECK(f.host.proposals().empty());

    std::optional<assist::ToolResult> accepted;
    CHECK_FALSE(f.call("propose", kCrate, accepted));
    REQUIRE(f.host.proposals().size() == 1);
    const assist::PendingProposal& card = f.host.proposals().front();
    CHECK(card.client.display() == "Claude Code");
    REQUIRE(card.summary.size() == 1);
    CHECK(card.summary[0] == "Create Cube 'Crate' at (2, 0, 0)");

    // Accept: the editor applies it (here straight to the scene) and the agent learns the new object's Guid.
    const u64 id = card.id;
    CHECK(f.host.accept(id, [&](const assist::PendingProposal& p) {
        assist::SceneExecutor executor(f.scene, nullptr);
        return assist::apply(p.proposal, f.scene, executor);
    }));
    CHECK(f.host.proposals().empty());
    REQUIRE(accepted);
    CHECK(accepted->error.empty());
    CHECK(accepted->value["accepted"] == true);
    CHECK(accepted->value["created"]["crate"].is_string());
    CHECK_FALSE(f.host.accept(id, nullptr)); // gone

    std::optional<assist::ToolResult> rejected;
    f.call("propose", kCrate, rejected);
    REQUIRE(f.host.proposals().size() == 1);
    CHECK(f.host.reject(f.host.proposals().front().id));
    REQUIRE(rejected);
    CHECK(rejected->value["accepted"] == false);

    // A failed apply is an error the agent sees; cancelAll answers whatever still waits.
    std::optional<assist::ToolResult> failed, cancelled;
    f.call("propose", kCrate, failed);
    f.host.accept(f.host.proposals().front().id, [](const assist::PendingProposal&) {
        return assist::ApplyResult{"operations[0]: boom", {}};
    });
    REQUIRE(failed);
    CHECK(failed->error.find("boom") != std::string::npos);
    f.call("propose", kCrate, cancelled);
    f.host.cancelAll("The project was closed");
    REQUIRE(cancelled);
    CHECK(cancelled->error.starts_with("The project was closed"));
    CHECK(f.host.proposals().empty());

    std::optional<assist::ToolResult> run;
    if (const assist::Tool* play = assist::findTool("play")) {
        REQUIRE(f.call(play->name, Json::object(), run));
        CHECK_FALSE(run->error.empty());
    }
}

TEST_CASE("agent settings: off by default, saved per machine in Library/ai.ayana") {
    const fs::path dir = fs::temp_directory_path() / ("ayana-agent-settings-" + std::to_string(std::rand()));
    const fs::path file = dir / "Library" / "ai.ayana";
    CHECK_FALSE(assist::loadAgentSettings(file).enabled);
    CHECK(assist::saveAgentSettings(file, {true, {"claude-code", "codex"}, {}}));
    assist::AgentSettings s = assist::loadAgentSettings(file);
    CHECK(s.enabled);
    CHECK(s.allowed == std::vector<std::string>{"claude-code", "codex"});
    CHECK_FALSE(s.assistMaySend("openai")); // Assist's consent is off by default (D-198)

    // Consent is for one provider: changing the provider asks again.
    s.assistConsent = "openai";
    CHECK(assist::saveAgentSettings(file, s));
    s = assist::loadAgentSettings(file);
    CHECK(s.assistMaySend("openai"));
    CHECK_FALSE(s.assistMaySend("anthropic"));
    CHECK_FALSE(s.assistMaySend(""));
    CHECK(s.enabled); // the agents' setting is kept alongside
    std::error_code ec;
    fs::remove_all(dir, ec);
}
