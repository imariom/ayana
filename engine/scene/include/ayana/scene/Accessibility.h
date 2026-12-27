#pragma once

// What a player needs to see, hear and follow a game (TODO 6.9, D-382): bigger text and UI, colors for color-blind players, captions, and
// less motion. A game's settings menu sets them, through the script API; they last until the game stops.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::scene {

// The three kinds of dichromacy: without the cones for red, green or blue.
enum class ColorVision : u8 { Normal, Protanopia, Deuteranopia, Tritanopia };
std::optional<ColorVision> colorVisionFromName(std::string_view name); // "none", "protanopia", "deuteranopia", "tritanopia"
std::string_view nameOf(ColorVision v);

// Three rows that linear colors are multiplied by.
using ColorMatrix = std::array<math::vec3, 3>;
inline constexpr ColorMatrix kSameColors{{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
math::vec3 through(const ColorMatrix& m, math::vec3 color);
ColorMatrix after(const ColorMatrix& second, const ColorMatrix& first); // first, then second
ColorMatrix seenWith(ColorVision v);                     // what someone sees
ColorMatrix helping(ColorVision v, float amount = 1.0f); // moves the differences they miss to colors they do see

struct Caption {
    std::string speaker, text;
    float left = 0.0f; // seconds
    u64 source = 0;    // the object whose sound it is; 0: a script's
};

struct Accessibility {
    float textScale = 1.0f; // UI texts, as far as they fit their boxes
    float uiScale = 1.0f;   // whole screen canvases
    ColorVision vision = ColorVision::Normal;
    float visionAmount = 1.0f;
    bool reduceMotion = false; // no camera shake, and UI animations don't move or grow
    bool captions = false;     // whether they're shown; they're kept either way
    float captionBackground = 0.75f;
    std::vector<Caption> shown; // the oldest first

    static constexpr usize kMostCaptions = 3;
    static constexpr float kSmallest = 0.5f, kLargest = 3.0f;
    // `text` may be a key of the project's strings. 0 seconds: as long as it takes to read.
    void caption(std::string_view text, float seconds, std::string_view speaker = {}, u64 source = 0);
    void silence(u64 source); // the sound was stopped
    void update(float dt);
};

// The game's settings (one per process, like strings()).
Accessibility& accessibility();

// How long a text takes to read.
float readingSeconds(std::string_view text);

} // namespace ayana::scene
