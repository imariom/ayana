#include "MockProvider.h"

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
    std::string prompt;
    if (user != request.turns.rend())
        for (const Block& b : user->blocks)
            if (b.kind == Block::Kind::Text) prompt = lower(b.text);
    const Block* lastResult = nullptr;
    if (!request.turns.empty() && request.turns.back().role == Turn::Role::ToolResults &&
        !request.turns.back().blocks.empty())
        lastResult = &request.turns.back().blocks.back();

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
