// What a player needs to see, hear and follow a game (D-382). See Accessibility.h.

#include "ayana/scene/Accessibility.h"

#include "ayana/scene/Localization.h"

#include <algorithm>
#include <utility>

namespace ayana::scene {

using math::vec3;

namespace {
constexpr std::pair<ColorVision, std::string_view> kNames[] = {
    {ColorVision::Normal, "none"}, {ColorVision::Protanopia, "protanopia"}, {ColorVision::Deuteranopia, "deuteranopia"}, {ColorVision::Tritanopia, "tritanopia"}};
}

std::optional<ColorVision> colorVisionFromName(std::string_view name) {
    for (const auto& [v, n] : kNames)
        if (n == name) return v;
    return std::nullopt;
}

std::string_view nameOf(ColorVision v) { return kNames[static_cast<usize>(v)].second; }

vec3 through(const ColorMatrix& m, vec3 color) { return {math::dot(m[0], color), math::dot(m[1], color), math::dot(m[2], color)}; }

ColorMatrix after(const ColorMatrix& second, const ColorMatrix& first) {
    ColorMatrix out;
    for (usize r = 0; r < 3; ++r) out[r] = first[0] * second[r].x + first[1] * second[r].y + first[2] * second[r].z;
    return out;
}

// Machado, Oliveira and Fernandes, "A Physiologically-based Model for Simulation of Color Vision Deficiency" (2009), at full severity.
ColorMatrix seenWith(ColorVision v) {
    switch (v) {
    case ColorVision::Normal: break;
    case ColorVision::Protanopia: return {{{0.152286f, 1.052583f, -0.204868f}, {0.114503f, 0.786281f, 0.099216f}, {-0.003882f, -0.048116f, 1.051998f}}};
    case ColorVision::Deuteranopia: return {{{0.367322f, 0.860646f, -0.227968f}, {0.280085f, 0.672501f, 0.047413f}, {-0.011820f, 0.042940f, 0.968881f}}};
    case ColorVision::Tritanopia: return {{{1.255528f, -0.076749f, -0.178779f}, {-0.078411f, 0.930809f, 0.147602f}, {0.004733f, 0.691367f, 0.303900f}}};
    }
    return kSameColors;
}

ColorMatrix helping(ColorVision v, float amount) {
    if (v == ColorVision::Normal) return kSameColors;
    // What's lost is the color less what's seen of it. It's added to the two channels that still tell colors apart.
    const ColorMatrix seen = seenWith(v);
    ColorMatrix lost;
    for (usize r = 0; r < 3; ++r) lost[r] = kSameColors[r] - seen[r];
    const ColorMatrix move = v == ColorVision::Tritanopia ? ColorMatrix{{{1.0f, 0.0f, 0.7f}, {0.0f, 1.0f, 0.7f}, {0.0f, 0.0f, 0.0f}}}
                                                          : ColorMatrix{{{0.0f, 0.0f, 0.0f}, {0.7f, 1.0f, 0.0f}, {0.7f, 0.0f, 1.0f}}};
    ColorMatrix out = after(move, lost);
    for (usize r = 0; r < 3; ++r) out[r] = kSameColors[r] + out[r] * std::clamp(amount, 0.0f, 1.0f);
    return out;
}

float readingSeconds(std::string_view text) {
    usize letters = 0;
    for (const char c : text) letters += (static_cast<unsigned char>(c) & 0xC0) != 0x80; // UTF-8's continuation bytes aren't letters
    return std::clamp(1.0f + 0.06f * static_cast<float>(letters), 1.5f, 8.0f);
}

void Accessibility::caption(std::string_view text, float seconds, std::string_view speaker, u64 source) {
    if (text.empty()) return;
    Caption c{std::string(speaker), strings().has(text) ? strings().get(text) : std::string(text), seconds, source};
    if (!c.speaker.empty() && strings().has(c.speaker)) c.speaker = strings().get(c.speaker);
    if (!(c.left > 0.0f)) c.left = readingSeconds(c.text);
    // Said again (footsteps, an alarm): it stays, instead of filling the screen.
    std::erase_if(shown, [&](const Caption& o) { return o.text == c.text && o.speaker == c.speaker; });
    shown.push_back(std::move(c));
    if (shown.size() > kMostCaptions) shown.erase(shown.begin());
}

void Accessibility::silence(u64 source) {
    if (source != 0) std::erase_if(shown, [source](const Caption& c) { return c.source == source; });
}

void Accessibility::update(float dt) {
    for (Caption& c : shown) c.left -= dt;
    std::erase_if(shown, [](const Caption& c) { return c.left <= 0.0f; });
}

Accessibility& accessibility() {
    static Accessibility a;
    return a;
}

} // namespace ayana::scene
