#pragma once

#include "ayana/core/Types.h"

#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace ayana {

// What a scope's time counts as in the editor's Profiler (D-208).
enum class ProfileGroup : u8 {
    Other,   // the editor itself, loading, anything without a group
    Game,    // scripts, game UI, animation, audio
    Physics,
    Render,  // building and submitting the frame's drawing
    Wait,    // blocked on the display or the GPU: not work
};
inline constexpr usize kProfileGroups = 5;

struct ProfileEntry {
    std::string name;
    ProfileGroup group = ProfileGroup::Other;
    u32 depth = 0; // 0 is directly under the frame
    u32 calls = 0;
    f64 ms = 0.0;  // with what's inside it
};

// One thread's frame: the scopes it went through, each before the ones inside it. A scope entered several times from
// the same place is one entry.
struct ProfileFrame {
    u64 number = 0;
    f64 ms = 0.0;
    std::vector<ProfileEntry> entries;
    std::array<f64, kProfileGroups> groupMs{}; // each group's own time; together they're the frame
    // The frame without its waits.
    f64 busyMs() const { return ms - groupMs[static_cast<usize>(ProfileGroup::Wait)]; }
};

// Times the AYANA_PROFILE_SCOPEs of the thread that calls beginFrame(). Nothing is recorded outside a frame, and then
// a scope costs one thread-local read. Always built in, unlike Tracy (Profile.h feeds both).
class Profiler {
public:
    ~Profiler();
    void beginFrame(u64 number);
    void endFrame(); // frame() is the finished one
    const ProfileFrame& frame() const { return m_frame; }

    void enter(const char* name);                     // the group it's inside
    void enter(const char* name, ProfileGroup group);
    void leave();

    // The profiler recording this thread's frame, or nullptr.
    static Profiler* current();

private:
    using Clock = std::chrono::steady_clock;
    struct Node {
        const char* name = "";
        ProfileGroup group = ProfileGroup::Other;
        usize parent = 0;
        u32 calls = 0;
        Clock::duration time{};
        Clock::duration inside{}; // in the scopes under it
        Clock::time_point start{};
    };
    void flatten(usize node, u32 depth);

    std::vector<Node> m_nodes; // 0 is the frame
    usize m_at = 0;
    u64 m_number = 0;
    ProfileFrame m_frame;
};

class ProfileScope {
public:
    explicit ProfileScope(const char* name) : m_profiler(Profiler::current()) {
        if (m_profiler) m_profiler->enter(name);
    }
    ProfileScope(const char* name, ProfileGroup group) : m_profiler(Profiler::current()) {
        if (m_profiler) m_profiler->enter(name, group);
    }
    ~ProfileScope() {
        if (m_profiler) m_profiler->leave();
    }
    ProfileScope(const ProfileScope&) = delete;
    ProfileScope& operator=(const ProfileScope&) = delete;

private:
    Profiler* m_profiler;
};

} // namespace ayana
