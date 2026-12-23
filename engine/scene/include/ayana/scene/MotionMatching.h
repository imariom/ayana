#pragma once

// Motion matching (TODO 4.16, D-291): a character's motion picked, every tenth of a second, from a library of motion: the
// moment whose pose is nearest to the one showing and whose path ahead is nearest to the one asked for.
//
// The library is made from three clips of the model, standing, walking and running in place: an hour (by default) of a
// figure following a seeded program of starts, stops, turns and changes of pace, with limited acceleration and turning,
// its legs at the pace of the blend of walk and run that matches its speed. Each frame of it has features: where the feet
// are and how they move, how the hips move, and where it will be and which way it will face a third, two thirds and a
// whole second later, all in the space of the figure on the ground.

#include "ayana/scene/Animation3D.h"

#include <array>
#include <string>
#include <vector>

namespace ayana::scene {

struct MotionSettings {
    std::string idle = "Idle", walk = "Walk", run = "Run"; // clips of the model
    std::string hips = "Hips", leftFoot = "Foot Left", rightFoot = "Foot Right";
    float walkSpeed = 1.4f, runSpeed = 3.6f; // units a second that the walk and the run go at
    float seconds = 3600.0f;                 // of motion in the library
    u32 seed = 1;
    bool operator==(const MotionSettings&) const = default;
};

class MotionDatabase {
public:
    static constexpr float kRate = 30.0f;   // frames a second
    static constexpr u32 kFeatures = 27;    // 6 feet's places, 6 their speeds, 3 the hips' speed, 6 the path's places, 6 its headings
    static constexpr u32 kAhead = 30;       // frames: how far ahead the path looks
    static constexpr u32 kGroup = 16;       // frames whose bounds a search tries first
    static constexpr u32 kLarge = 16;       // groups whose bounds it tries before theirs

    // A moment of the library: the figure's place on the ground and heading (radians from +Z towards +X), its speed, and
    // where its step cycle and its idle clip are.
    struct Frame {
        float x = 0.0f, z = 0.0f, heading = 0.0f;
        float speed = 0.0f;
        float phase = 0.0f; // 0 to 1 round the step cycle
        float idle = 0.0f;  // seconds into the idle clip
    };

    // Made from a rig's clips. error() says what's missing when it can't be.
    static MotionDatabase build(const Rig& rig, const MotionSettings& settings);
    const std::string& error() const { return m_error; }
    bool ok() const { return m_error.empty() && !m_frames.empty(); }
    const MotionSettings& settings() const { return m_settings; }

    u32 frames() const { return static_cast<u32>(m_frames.size()); }
    const Frame& frame(u32 i) const { return m_frames[i]; }
    Frame at(float frame) const;     // between frames
    Pose pose(float frame) const;    // the figure's pose there, in place
    const float* features(u32 frame) const { return &m_features[usize{frame} * kFeatures]; } // normalized and weighed
    bool searchable(u32 frame) const { return frame + kAhead < frames(); }

    // A query: the pose part of a frame's features, and a path (the 12 path features, as they are, before normalizing).
    std::array<float, kFeatures> query(u32 frame, const std::array<float, 12>& path) const;
    float cost(u32 frame, const std::array<float, kFeatures>& q) const;
    // The nearest frame and its cost; `tested`: how many frames it compared, the rest skipped a group at a time. `hint`:
    // a frame to try first (the one showing), so that more can be skipped.
    u32 search(const std::array<float, kFeatures>& q, float& best, u32* tested = nullptr, u32 hint = ~0u) const;
    u32 searchSlowly(const std::array<float, kFeatures>& q, float& best) const; // every frame, for tests

private:
    void computeFeatures(const Rig& rig);
    Rig m_rig;
    MotionSettings m_settings;
    std::string m_error;
    i32 m_idle = -1, m_walk = -1, m_run = -1;
    std::vector<Frame> m_frames;
    std::vector<float> m_features;
    std::array<float, kFeatures> m_mean{}, m_scale{};
    std::vector<float> m_low, m_high;       // each group's bounds
    std::vector<float> m_bigLow, m_bigHigh; // and each large group's
};

} // namespace ayana::scene
