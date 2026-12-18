#pragma once

// Time-travel debugging (TODO 4.2, D-284): Play is recorded frame by frame, as what changed (SceneDelta's entity states),
// within a memory budget and a number of seconds. While the game is paused, the scene can be shown as it was at any
// recorded frame, then put back as it is. Looking only: the game doesn't go on from the past.

#include "ayana/scene/SceneDelta.h"

#include <deque>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class Recorder {
public:
    struct Limits {
        double seconds = 30.0;           // the oldest frames go past this
        usize bytes = 256u * 1024 * 1024; // or past this, about
    };

    // From this scene on. Forgets an earlier recording.
    void start(const Scene& scene, Limits limits);
    void start(const Scene& scene) { start(scene, Limits{}); }
    void stop(); // forgets it
    bool recording() const { return m_recording; }

    // After a frame of Play: what changed since the last one. `time`: game seconds.
    void record(const Scene& scene, double time);

    usize frames() const { return m_frames.size(); }
    double timeOf(usize frame) const { return m_frames[frame].time; }
    usize bytes() const { return m_bytes; } // about: the kept states' components

    // Shows the scene as it was at a frame (the present is kept the first time). Nothing must run meanwhile.
    void show(Scene& scene, usize frame);
    bool showing() const { return m_showing; }
    usize shown() const { return m_shown; }
    // The scene as it was before show().
    void present(Scene& scene);

    // Where an entity was over the recording, its local position each frame it existed: its ghost trail.
    std::vector<math::vec3> trail(const Guid& guid) const;

private:
    struct Frame {
        double time = 0.0;
        std::vector<EntityState> states; // the entities that changed (exists = false: gone)
        usize bytes = 0;
    };
    static usize sizeOf(const EntityState& s);
    void trim();

    bool m_recording = false;
    Limits m_limits;
    std::unordered_map<Guid, EntityState> m_base; // the scene before the oldest kept frame
    std::unordered_map<Guid, EntityState> m_last; // as recorded last: what a new frame is compared with
    std::deque<Frame> m_frames;
    usize m_bytes = 0;
    bool m_showing = false;
    usize m_shown = 0;
    std::vector<EntityState> m_present;
};

} // namespace ayana::scene
