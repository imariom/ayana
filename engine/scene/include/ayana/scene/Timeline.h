#pragma once

// Cinematic timelines (TODO 5.14, D-365): a cutscene, an intro or a moment in play, laid out in seconds as a .timeline
// asset and played by the Timeline component. Tracks say what happens: which camera shows, what an object's fields are, the
// clips of a character, sounds, and events that scripts hear.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Type.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class AnimatorSystem2D;
class AnimatorSystem3D;

// A timeline, as text:
//   length = 12                      (seconds; 0: until its last item)
//   track = camera
//   shot = 0 0 Wide                  (when, the seconds it blends from the one before, and the object with the camera)
//   shot = 9 1.5                     (no object: back to the game's own camera)
//   track = field Door : rotation    (an object, and position, rotation, scale or Component.field, as the Inspector shows them)
//   key = 0 smooth 0 0 0             (when, how it goes on to the next key, and the value)
//   track = active Lamp
//   active = 3 on                    (when, on or off)
//   track = clip Hero
//   clip = 0 0.2 loop Walk           (when, the seconds it fades, loop or once, and the animation; none: its animator's own)
//   track = sound voice              (the volume group: effects, music or voice)
//   sound = 2.5 0.8 Audio/hello.wav  (when, how loud, and the file)
//   track = event
//   event = 6 door_opened            (when, and the name that events.on listens for)
// Objects go by name: one under the timeline's own object first, then any in the scene; "Door/Handle" is a Handle right
// under a Door, and "." is the timeline's own object.
struct Timeline {
    enum class Ease : u8 { Step, Linear, Smooth, In, Out, Curve }; // Curve: through the keys without stopping at them
    struct Item {
        float at = 0.0f;         // seconds
        Ease ease = Ease::Smooth; // Field
        math::vec4 value{};      // Field; Active: x
        float amount = 0.0f;     // Camera, Clip: the seconds it blends; Sound: how loud
        bool loop = true;        // Clip
        std::string name;        // the camera's object, the animation, the file, the event
        bool operator==(const Item&) const = default;
    };
    struct Track {
        enum class Kind : u8 { Camera, Field, Active, Clip, Sound, Event } kind = Kind::Field;
        std::string object; // Field, Active, Clip
        std::string field;  // Field
        SoundGroup group = SoundGroup::Effects; // Sound
        i32 width = 1;      // Field: how many numbers a key has
        std::vector<Item> items; // in rising order
        bool operator==(const Track&) const = default;
    };
    float length = 0.0f;
    std::vector<Track> tracks;
    bool operator==(const Timeline&) const = default;

    float seconds() const; // `length`, or up to the last item
};
const char* timelineKindName(Timeline::Track::Kind kind);
const char* timelineEaseName(Timeline::Ease ease);

// A bad line is an error naming it; the rest is still read. Writing gives the text back in a fixed form.
Timeline parseTimeline(std::string_view text, std::vector<std::string>& errors);
std::string writeTimeline(const Timeline& timeline);
void sortTimeline(Timeline::Track& track); // its items by time; those at the same time stay as they are

// A field track's value at a time. Before the first key it's the first's, after the last the last's.
math::vec4 timelineValue(const Timeline::Track& track, float seconds);
// The item that's going on at a time: the last one that has begun. -1: none has.
i32 timelineItem(const Timeline::Track& track, float seconds);

// The object a track means, or kNoEntity.
EntityId timelineObject(const Scene& scene, EntityId owner, std::string_view name);

// A field by its path: "position", "rotation" (degrees), "scale", all under the parent as in the Inspector, or "Light.intensity".
struct TimelineField {
    enum class Own : u8 { None, Position, Rotation, Scale } own = Own::None;
    const reflect::TypeInfo* type = nullptr;
    const reflect::FieldInfo* field = nullptr;
    i32 width = 1;        // numbers in it
    bool steps = false;   // it can't be in between: a switch, a choice, a whole number is rounded instead
};
std::optional<TimelineField> timelineField(const Scene& scene, EntityId e, std::string_view path, std::string& error);
math::vec4 readTimelineField(Scene& scene, EntityId e, const TimelineField& field);
void writeTimelineField(Scene& scene, EntityId e, const TimelineField& field, math::vec4 value);
// Every path that `e` has to offer.
std::vector<std::string> timelineFields(const Scene& scene, EntityId e);

// Runs the Timeline components.
class TimelineSystem {
public:
    using TextLoader = std::function<std::optional<std::string>(const std::string& path)>;
    void setLoader(TextLoader loader) { m_loader = std::move(loader); }

    struct Event {
        EntityId entity;
        enum class Kind : u8 { Named, Sound, Finished } kind = Kind::Named;
        std::string name;    // the event, or the sound's file
        float volume = 1.0f; // Sound
        SoundGroup group = SoundGroup::Effects;
    };
    // Moves those that play on by `dt` and shows them. `moved` hears of each object put somewhere else. Animators must run after it.
    std::vector<Event> update(Scene& scene, float dt, const std::function<void(EntityId)>& moved = {});
    // Shows a timeline at a time, without events or sounds.
    void show(Scene& scene, EntityId owner, const Timeline& timeline, float seconds, const std::function<void(EntityId)>& moved = {});

    void play(TimelinePlayer& p, float from = 0.0f);
    void stop(Scene& scene, EntityId e); // where it is; the camera is the game's again
    // Goes to its end at once, with the events and not the sounds on the way: what a Skip button does.
    std::vector<Event> finish(Scene& scene, EntityId e, const std::function<void(EntityId)>& moved = {});

    void setQuiet(bool quiet) { m_quiet = quiet; } // an editor's preview says what's missing in its own way
    EntityId object(const Scene& scene, EntityId owner, const std::string& name); // timelineObject, remembered
    void forgetObjects() { m_found.clear(); }

    const Timeline* timeline(const std::string& path); // null: none, or it can't be read (said once)
    void invalidate(std::string_view path = {});

private:
    void passed(const Timeline& t, EntityId e, float from, float to, bool first, bool sounds, std::vector<Event>& out) const;
    void release(Scene& scene, EntityId e);
    void warnOnce(const std::string& what);
    struct Found {
        EntityId entity = kNoEntity;
        int wait = 0;
    };
    std::unordered_map<u64, std::unordered_map<std::string, Found>> m_found; // by the timeline's object

    TextLoader m_loader;
    std::unordered_map<std::string, std::unique_ptr<Timeline>> m_timelines;
    std::unordered_map<std::string, bool> m_warned;
    bool m_quiet = false;
    EntityId m_camera = kNoEntity; // whose timeline has the camera
};

} // namespace ayana::scene
