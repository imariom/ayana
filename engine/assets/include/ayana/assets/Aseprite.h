#pragma once

// Aseprite files (TODO 4.3, D-282), read directly from their documented format
// (https://github.com/aseprite/aseprite/blob/main/docs/ase-file-specs.md): each frame's visible layers flattened into a
// sprite sheet, how long each frame shows, the tags, and pivots from slices.

#include "ayana/assets/Image.h"
#include "ayana/assets/Import.h"
#include "ayana/core/Types.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ayana::assets {

struct AsepriteFile {
    u32 width = 0, height = 0; // the canvas: every frame's size
    struct Frame {
        ImageData image;          // RGBA, width x height
        u32 milliseconds = 100;   // how long it shows
        math::vec2 pivot{0.5f, 0.5f}; // 0, 0 the bottom left; from a slice with a pivot, else the middle
    };
    std::vector<Frame> frames;
    struct Tag {
        std::string name;
        u32 from = 0, to = 0; // frames, both included
        enum class Direction : u8 { Forward, Reverse, PingPong, PingPongReverse } direction = Direction::Forward;
        u32 repeat = 0; // times it plays; 0: forever
    };
    std::vector<Tag> tags;
};

// Whether these bytes are an Aseprite file (.aseprite, .ase): its magic number.
bool isAseprite(std::span<const u8> bytes);
std::optional<AsepriteFile> readAseprite(std::span<const u8> bytes, std::string* error = nullptr);

// The frames side by side in rows (as near square as the count allows), and where each is, with its pivot.
struct AsepriteSheet {
    ImageData image;
    std::vector<SpriteFrame> frames;
};
AsepriteSheet asepriteSheet(const AsepriteFile& file);

// A tag as a clip of the sheet's frames at one rate: each frame repeated for as long as it shows, in the tag's
// direction. The rate is the frames' common step (at least 10 milliseconds), so their timing is kept.
struct AsepriteClip {
    std::vector<i32> frames;
    float fps = 10.0f;
    bool loop = true;
};
std::optional<AsepriteClip> asepriteClip(const AsepriteFile& file, std::string_view tag);

} // namespace ayana::assets
