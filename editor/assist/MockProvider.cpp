#include "MockProvider.h"

#include "GraphHelp.h"
#include "ScriptHelp.h"

#include "../flow/FlowGraph.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace ayana::editor::assist {

namespace {

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool mentions(const std::string& text, std::initializer_list<const char*> words) {
    return std::ranges::all_of(words, [&](const char* w) { return text.find(w) != std::string::npos; });
}

constexpr const char* kExample = "Example answer (the mock provider reads nothing from your project):\n\n";

const char* exampleAnswer(const std::string& p) {
    if (mentions(p, {"torch"}) || mentions(p, {"flicker"}))
        return "A warm point light with a short script that makes it flicker would do this:\n\n"
               "1. An object \"Torch Light\" with a Light 2D: warm orange, radius 4.5, intensity 1.7.\n"
               "2. Assets/Scripts/Flicker.cs on it:\n\n"
               "using Ayana;\nusing System;\n\npublic class Flicker : Behaviour\n{\n    float time;\n\n"
               "    public override void OnUpdate(float dt)\n    {\n        time += dt;\n"
               "        if (Entity.Light2D is Light2D light)\n"
               "            light.Intensity = 1.7f + MathF.Sin(time * 11f) * 0.15f;\n    }\n}\n";
    if (mentions(p, {"jump"}))
        return "The usual causes to check:\n\n1. The player has no Rigidbody 2D, or its Body Type isn't Dynamic.\n"
               "2. The jump runs every frame instead of only when the key goes down (use Input.Pressed).\n"
               "3. The ground check never succeeds: the ground has no collider, or it's on a layer that doesn't "
               "collide with the player.";
    if (mentions(p, {"coin"}) || mentions(p, {"collect"}))
        return "This script collects a coin when the player touches it. The coin needs a Collider 2D marked "
               "\"Is Trigger\".\n\nAssets/Scripts/CoinPickup.cs:\n\n"
               "using Ayana;\n\npublic class CoinPickup : Behaviour\n{\n"
               "    public override void OnTriggerEnter(Entity other)\n    {\n"
               "        if (other.Tag != \"Player\") return;\n        Audio.Play(\"Audio/coin.wav\");\n"
               "        Entity.Destroy();\n    }\n}\n";
    return nullptr;
}

usize timesIn(const std::string& text, const std::string& part) {
    usize n = 0;
    for (usize at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}

// The line as a note, and as much before it as makes it the only such place.
Json asNote(const ScriptAsked& a) {
    std::string old = a.line, fresh = a.line;
    fresh.insert(std::min(fresh.find_first_not_of(" \t"), fresh.size()), std::string(lineComment(a.language)) + " ");
    std::vector<std::string> before;
    usize from = 0;
    for (int i = 1; i < a.number; ++i) {
        const usize end = a.text.find('\n', from);
        if (end == std::string::npos) break;
        before.push_back(a.text.substr(from, end - from));
        from = end + 1;
    }
    while (timesIn(a.text, old) > 1 && !before.empty()) {
        old = before.back() + "\n" + old;
        fresh = before.back() + "\n" + fresh;
        before.pop_back();
    }
    return {{"op", "edit_script"}, {"file", a.file}, {"old", old}, {"new", fresh}};
}

// A coin that goes away with a sound when the player touches it.
std::string coinGraph(std::string_view language) {
    return std::format(R"(flow 1
language {}

node 1 trigger_enter 0 0
  then -> 2
node 2 if 240 0
  condition <- 3 result
  then -> 5
node 3 equals 0 160
  a <- 4 result
  b = "Player"
node 4 object.tag -240 160
  object <- 1 other
node 5 audio.play 480 0
  path = "Audio/coin.wav"
  then -> 6
node 6 object.destroy 720 0
)", language);
}

} // namespace

void MockProvider::say(std::string_view text) {
    // A word at a time, like a stream.
    usize start = 0;
    while (start < text.size()) {
        usize end = text.find(' ', start);
        end = end == std::string_view::npos ? text.size() : end + 1;
        ProviderEvent e;
        e.kind = ProviderEvent::Kind::Text;
        e.text = std::string(text.substr(start, end - start));
        m_queue.push_back(std::move(e));
        start = end;
    }
}

void MockProvider::call(const std::string& tool, Json input) {
    ProviderEvent e;
    e.kind = ProviderEvent::Kind::ToolCall;
    e.call.kind = Block::Kind::ToolCall;
    e.call.callId = std::format("mock-{}-{}", tool, m_nextCall++);
    e.call.tool = tool;
    e.call.input = std::move(input);
    m_queue.push_back(std::move(e));
}

void MockProvider::done(ProviderEvent::Stop stop) {
    ProviderEvent e;
    e.kind = ProviderEvent::Kind::Done;
    e.stop = stop;
    m_queue.push_back(std::move(e));
}

void MockProvider::start(const ProviderRequest& request) {
    m_requests.push_back(request);
    m_queue.clear();

    // The request is the last text of the last user turn; what came back since decides the step.
    const auto user = std::ranges::find_if(request.turns.rbegin(), request.turns.rend(),
                                           [](const Turn& t) { return t.role == Turn::Role::User; });
    std::string prompt, asked, attached;
    if (user != request.turns.rend())
        for (const Block& b : user->blocks)
            if (b.kind == Block::Kind::Text) {
                if (b.text.starts_with("[Script] ") || b.text.starts_with("[Graph] ")) attached = b.text;
                else asked = b.text, prompt = lower(b.text);
            }
    const Block* lastResult = nullptr;
    if (!request.turns.empty() && request.turns.back().role == Turn::Role::ToolResults &&
        !request.turns.back().blocks.empty())
        lastResult = &request.turns.back().blocks.back();

    // A script from the Code panel: a real answer to it needs an AI, so what's shown is how one arrives.
    if (const std::optional<ScriptAsked> a = readRequest(asked, attached)) {
        const std::string where = std::format("line {} of {}", a->number, a->file);
        if (a->ask == ScriptQuestion::Ask::Explain) {
            say(std::format("Example answer (the mock provider doesn't understand code): this is {}, in {}:\n\n{}\n\n{}An AI provider, set in Preferences > AI, would say what it does here.", where,
                            codeLanguageName(a->language), a->line, a->error.empty() ? "" : "What's wrong with it: " + a->error + "\n\n"));
            done(ProviderEvent::Stop::EndTurn);
        } else if (!lastResult) {
            say(std::format("Example fix (the mock provider doesn't understand code): it only turns {} into a note, so that the rest runs.", where));
            call("propose", {{"title", std::format("Turn line {} into a note", a->number)}, {"operations", Json::array({asNote(*a)})}});
            done(ProviderEvent::Stop::ToolUse);
        } else {
            const Json outcome = lastResult->isError ? Json() : Json::parse(lastResult->text, nullptr, false);
            if (lastResult->isError || !outcome.is_object()) say("That didn't work: " + lastResult->text);
            else if (outcome.value("accepted", false)) say(std::format("Done: {} is a note now. Edit > Undo takes it back.", where));
            else say("OK, I left the script as it was.");
            done(ProviderEvent::Stop::EndTurn);
        }
        return;
    }
    // A graph from the Flow panel: as with a script, what's shown is how a change arrives.
    if (const std::optional<GraphQuestion> q = readGraphRequest(asked, attached)) {
        if (!lastResult) {
            flow::Graph graph = flow::readGraph(q->text).graph;
            if (graph.nodes.empty()) {
                say("That graph has no nodes yet.");
                return done(ProviderEvent::Stop::EndTurn);
            }
            std::string note = q->wanted;
            std::ranges::replace(note, '\n', ' ');
            const auto leads = std::ranges::find_if(graph.nodes, [](const flow::Node& n) { return !n.then.empty(); });
            flow::Node* first = leads == graph.nodes.end() ? nullptr : graph.find(leads->then.begin()->second);
            (first ? *first : graph.nodes.front()).note = note;
            say("Example change (the mock provider doesn't understand graphs): it only writes what you asked for as a note on a node.");
            call("propose", {{"title", "Write a note"}, {"operations", Json::array({{{"op", "graph"}, {"file", q->file}, {"text", flow::write(graph)}}})}});
            done(ProviderEvent::Stop::ToolUse);
        } else {
            const Json outcome = lastResult->isError ? Json() : Json::parse(lastResult->text, nullptr, false);
            if (lastResult->isError || !outcome.is_object()) say("That didn't work: " + lastResult->text);
            else if (outcome.value("accepted", false)) say("Done: the note is in the graph and its script. Edit > Undo takes it back.");
            else say("OK, I left the graph as it was.");
            done(ProviderEvent::Stop::EndTurn);
        }
        return;
    }
    if (mentions(prompt, {"flow"}) && (mentions(prompt, {"coin"}) || mentions(prompt, {"graph"}))) {
        if (!lastResult) {
            say("I'll look at what's selected.");
            call("get_selection", Json::object());
            done(ProviderEvent::Stop::ToolUse);
        } else if (lastResult->callId.starts_with("mock-get_selection-")) {
            const Json found = Json::parse(lastResult->text, nullptr, false);
            const char* language = mentions(prompt, {"c#"}) ? "csharp" : mentions(prompt, {"c++"}) ? "cpp" : "lua";
            constexpr const char* kFile = "Assets/Scripts/CoinPickup.flow";
            Json operations = Json::array({{{"op", "graph"}, {"file", kFile}, {"text", coinGraph(language)}}});
            const bool any = found.is_object() && found.contains("selection") && !found["selection"].empty();
            if (any) operations.push_back({{"op", "add_script"}, {"target", found["selection"].back()["guid"]}, {"file", kFile}});
            say(any ? "Here's a graph for the selected object: it goes away with a sound when the player touches it. It needs a Collider 2D that's a trigger."
                    : "Here's a graph for a coin: it goes away with a sound when the player touches it. Drag it onto the coin afterwards.");
            call("propose", {{"title", "Make a coin pickup"}, {"operations", std::move(operations)}});
            done(ProviderEvent::Stop::ToolUse);
        } else {
            const Json outcome = lastResult->isError ? Json() : Json::parse(lastResult->text, nullptr, false);
            if (lastResult->isError || !outcome.is_object()) say("That didn't work: " + lastResult->text);
            else if (outcome.value("accepted", false)) say("Done: double-click CoinPickup.flow in Assets to see the graph. Edit > Undo takes it back.");
            else say("OK, I made nothing. What would you like instead?");
            done(ProviderEvent::Stop::EndTurn);
        }
        return;
    }
    if (mentions(prompt, {"cube"}) && mentions(prompt, {"crate"})) {
        if (!lastResult) {
            say("I'll look at the scene first.");
            call("get_scene", Json::object());
            done(ProviderEvent::Stop::ToolUse);
        } else if (lastResult->callId.starts_with("mock-get_scene-")) {
            say("Here's the change: a cube named Crate at (2, 0, 0). Accept it to apply it as one undo step.");
            call("propose", {{"title", "Create Crate"},
                             {"operations", Json::array({{{"op", "create"},
                                                          {"kind", "Cube"},
                                                          {"name", "Crate"},
                                                          {"position", {2, 0, 0}},
                                                          {"as", "crate"}}})}});
            done(ProviderEvent::Stop::ToolUse);
        } else {
            const Json outcome = lastResult->isError ? Json() : Json::parse(lastResult->text, nullptr, false);
            if (lastResult->isError || !outcome.is_object())
                say("That didn't work: " + lastResult->text);
            else if (outcome.value("accepted", false))
                say("Done: Crate is in the scene at (2, 0, 0). Edit > Undo takes it back.");
            else
                say("OK, I left the scene as it was. What would you like instead?");
            done(ProviderEvent::Stop::EndTurn);
        }
        return;
    }
    if (const char* answer = exampleAnswer(prompt)) {
        say(std::string(kExample) + answer);
    } else {
        say("This is the mock provider: it knows a few example requests and calls no AI service. Try one of the "
            "examples, or pick OpenAI or Anthropic in Preferences > AI.");
    }
    done(ProviderEvent::Stop::EndTurn);
}

std::vector<ProviderEvent> MockProvider::poll() {
    std::vector<ProviderEvent> out;
    const usize n = m_eventsPerPoll == 0 ? m_queue.size() : std::min(m_eventsPerPoll, m_queue.size());
    for (usize i = 0; i < n; ++i) {
        out.push_back(std::move(m_queue.front()));
        m_queue.pop_front();
    }
    return out;
}

} // namespace ayana::editor::assist
