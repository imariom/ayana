#pragma once

// Characters made in Spine (http://en.esotericsoftware.com/spine-json-format, /spine-atlas-format), read from its JSON export and
// the atlas next to it (TODO 6.5, D-378). Written from the documented formats: nothing of Spine's runtimes is used.
// scene/SpineImport.h poses them and makes a prefab, clips and an animator.

#include "ayana/assets/Import.h"
#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {

// Whether a .json file is a Spine export, from its first kilobyte.
bool isSpineJson(std::string_view start);

// One number over time. Before its first key it's the setup's.
struct SpineChannel {
    struct Key {
        float time = 0.0f, value = 0.0f;
        enum class Next : u8 { Straight, Held, Curved } next = Next::Straight;
        math::vec4 curve{}; // Curved: two points between this key and the next, each a time and a value
    };
    std::vector<Key> keys; // in rising order
    float at(float time, float setup) const;
};

// Angles in degrees, counter-clockwise; lengths in Spine's units (its pictures' pixels), y up.
struct SpineBone {
    std::string name;
    i32 parent = -1; // before this one
    float length = 0.0f;
    enum Value : u8 { X, Y, Rotation, ScaleX, ScaleY, ShearX, ShearY, kValues };
    float setup[kValues] = {0, 0, 0, 1, 1, 0, 0};
    enum class Inherit : u8 { Normal, OnlyTranslation, NoRotationOrReflection, NoScale, NoScaleOrReflection } inherit = Inherit::Normal;
    bool bySkin = false; // there only while a skin that names it is worn
};

struct SpineSlot {
    std::string name;
    i32 bone = 0;
    math::vec4 color{1, 1, 1, 1};
    std::string shape; // the attachment it shows at first
    bool additive = false;
};

struct SpinePull { // where a point is on a bone, and how much it follows it
    i32 bone = 0;
    math::vec2 at{};
    float weight = 1.0f;
};

struct SpineShape { // an attachment that's drawn
    i32 slot = 0;
    std::string name;   // what slots and animations call it
    std::string region; // in the atlas
    math::vec4 color{1, 1, 1, 1};
    bool mesh = false;
    // A region: where its middle is on the slot's bone, and its size.
    math::vec2 position{}, scale{1, 1}, size{};
    float rotation = 0.0f;
    // A mesh. `uvs` are parts of the whole picture, y down.
    std::vector<math::vec2> uvs;
    std::vector<i32> triangles;
    std::vector<SpinePull> pulls;  // of all its points, one after another
    std::vector<i32> firstPull; // of each point, and one past the last
    std::string bendsSkin, bendsAs; // whose deform keys bend it: its own skin and name, or a linked mesh's source's
};

struct SpinePath { // an attachment that bones go along: for each of its corners three points, the one before it, itself and the one after
    i32 slot = 0;
    std::string name;
    bool closed = false;
    std::vector<SpinePull> pulls;
    std::vector<i32> firstPull;
};

struct SpineSkin {
    std::string name;
    std::vector<SpineShape> shapes;
    std::vector<SpinePath> paths;
    std::vector<i32> bones; // that are there with it, and those they hang from
};

struct SpineConstraint {
    enum class Kind : u8 { Reach, Follow, Along } kind = Kind::Reach; // its IK, transform and path constraints
    std::string name;
    i32 order = 0;
    std::vector<i32> bones;
    i32 target = 0; // a bone; Along: the slot with the path
    // Reach
    enum ReachValue : u8 { Mix, Softness, Bend, Compress, Stretch, kReachValues }; // the last three: 1 is on
    // Follow: how much of each it takes on
    enum FollowValue : u8 { MixRotate, MixX, MixY, MixScaleX, MixScaleY, MixShearY, kFollowValues };
    // Along: how far along the path the first bone is, how far apart they are, and how much of it they take on
    enum AlongValue : u8 { Position, Spacing, AlongRotate, AlongX, AlongY, kAlongValues };
    static constexpr usize kValues = kFollowValues; // the most
    float setup[kValues] = {};
    bool uniform = false;
    // Follow: what's added to the target's
    float rotation = 0, x = 0, y = 0, scaleX = 0, scaleY = 0, shearY = 0;
    bool local = false, relative = false;
    // Along
    bool part = true; // Position is a part of the path, not a length
    enum class Space : u8 { Length, Fixed, Part, Shared } space = Space::Length;
    enum class Turn : u8 { Tangent, Chain, ChainScale } turn = Turn::Tangent;
};

struct SpineAnimation {
    std::string name;
    float seconds = 0.0f;
    struct Track {
        i32 of = 0; // the bone, slot or constraint
        u8 value = 0;
        SpineChannel channel;
    };
    std::vector<Track> bones, constraints;
    std::vector<Track> colors; // value: red, green, blue, alpha
    struct Shown {
        float time = 0.0f;
        std::string shape; // none: empty
    };
    std::vector<std::pair<i32, std::vector<Shown>>> shapes; // of a slot
    struct Order {
        float time = 0.0f;
        std::vector<i32> slots; // from the back
    };
    std::vector<Order> orders;
    struct Event {
        float time = 0.0f;
        std::string name;
    };
    std::vector<Event> events;
    struct Bend { // a mesh's points moved: numbers to add to each pull's place
        std::string skin, shape;
        i32 slot = 0;
        std::vector<std::vector<float>> keys;
        SpineChannel along; // which of `keys`: 0 to their count
    };
    std::vector<Bend> bends;
};

struct SpineFile {
    std::string version;
    std::vector<SpineBone> bones;
    std::vector<SpineSlot> slots; // from the back
    std::vector<SpineSkin> skins;
    std::vector<SpineConstraint> constraints; // in the order they're done
    std::vector<SpineAnimation> animations;
    std::vector<std::string> warnings; // what's in the file but isn't done
};
std::optional<SpineFile> readSpineFile(std::string_view json, std::string* error = nullptr);

struct SpineAtlas {
    struct Page {
        std::string image;
        math::vec2 size{};
        bool premultiplied = false;
    };
    struct Region {
        std::string name;
        i32 page = 0;
        math::vec2 at{}, size{};       // in the page, from its top left; `size` as it was before it was turned
        math::vec2 cut{}, whole{};     // what was cut off at the left and the bottom, and its size with that
        i32 turned = 0;                // degrees, counter-clockwise, that it's turned in the page
        // Where a part of the whole picture (0 to 1, y down) is in the page, in pixels.
        math::vec2 place(math::vec2 uv) const;
    };
    std::vector<Page> pages;
    std::vector<Region> regions;
    const Region* find(std::string_view name) const;
};
// How it's brought in: its asset's settings.
struct SpineImport {
    float pixelsPerUnit = 100.0f; // spine.pixels_per_unit: Spine's units in one of the world's
    bool operator==(const SpineImport&) const = default;
    static SpineImport from(const ImportSettings& settings);
    void store(ImportSettings& settings) const;
};

std::optional<SpineAtlas> readSpineAtlas(std::string_view text, std::string* error = nullptr);

} // namespace ayana::assets
