#include "AssistMock.h"

#include <algorithm>
#include <cctype>

namespace ayana::editor::assist::mock {

namespace {

bool mentions(const std::string& text, std::initializer_list<const char*> words) {
    return std::all_of(words.begin(), words.end(),
                       [&](const char* w) { return text.find(w) != std::string::npos; });
}

} // namespace

Reply replyTo(std::string_view prompt) {
    std::string p(prompt);
    std::transform(p.begin(), p.end(), p.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    using Kind = Change::Kind;

    if (mentions(p, {"cube", "crate"}))
        return {"Here's the change I'd make.",
                Proposal{"Create \"Crate\"",
                         {{Kind::Add, "Object \"Crate\" at the top of the Hierarchy"},
                          {Kind::Add, "Mesh Renderer (Cube)"},
                          {Kind::Modify, "Transform: position (2, 0, 0)"}},
                         "", ""}};
    if (mentions(p, {"torch"}) || mentions(p, {"flicker"}))
        return {"A warm point light with a short script to make it flicker would do this.",
                Proposal{"Add a flickering torch light",
                         {{Kind::Add, "Object \"Torch Light\""},
                          {Kind::Add, "Light 2D: warm orange, radius 4.5, intensity 1.7"},
                          {Kind::NewFile, "Assets/Scripts/Flicker.cs"}},
                         "Flicker.cs",
                         "using Ayana;\nusing System;\n\npublic class Flicker : Behaviour\n{\n    float time;\n\n"
                         "    public override void OnUpdate(float dt)\n    {\n        time += dt;\n"
                         "        if (Entity.Light2D is Light2D light)\n"
                         "            light.Intensity = 1.7f + MathF.Sin(time * 11f) * 0.15f;\n    }\n}\n"}};
    if (mentions(p, {"jump"}))
        return {"A real Assist would read your scripts and the Console first. This preview reads nothing, so here "
                "are the usual causes to check:\n\n1. The player has no Rigidbody 2D, or its Body Type isn't "
                "Dynamic.\n2. The jump runs every frame instead of only when the key goes down "
                "(use Input.Pressed).\n3. The ground check never succeeds: the ground has no collider, or it's on "
                "a layer that doesn't collide with the player.",
                std::nullopt};
    if (mentions(p, {"coin"}) || mentions(p, {"collect"}))
        return {"This script collects a coin when the player touches it. The coin needs a Collider 2D marked "
                "\"Is Trigger\".",
                Proposal{"Add a coin pickup script",
                         {{Kind::NewFile, "Assets/Scripts/CoinPickup.cs"},
                          {Kind::Add, "C# Script (CoinPickup) on the selected object"}},
                         "CoinPickup.cs",
                         "using Ayana;\n\npublic class CoinPickup : Behaviour\n{\n"
                         "    public override void OnTriggerEnter(Entity other)\n    {\n"
                         "        if (other.Tag != \"Player\") return;\n        Audio.Play(\"Audio/coin.wav\");\n"
                         "        Entity.Destroy();\n    }\n}\n"}};
    return {"This is a preview with a few scripted examples, so I can't answer that yet. Try one of the example "
            "requests.",
            std::nullopt, false};
}

} // namespace ayana::editor::assist::mock
