#include "ayana/core/Profiler.h"

#include "ayana/core/Assert.h"

#include <cstring>

namespace ayana {

namespace {
thread_local Profiler* t_current = nullptr;

f64 toMs(std::chrono::steady_clock::duration d) { return std::chrono::duration<f64, std::milli>(d).count(); }
} // namespace

Profiler* Profiler::current() { return t_current; }

Profiler::~Profiler() {
    if (t_current == this) t_current = nullptr;
}

void Profiler::beginFrame(u64 number) {
    AYANA_ASSERT(t_current == nullptr, "a profiled frame is already open on this thread");
    m_number = number;
    m_nodes.clear();
    m_nodes.push_back({.name = "Frame", .calls = 1, .start = Clock::now()});
    m_at = 0;
    t_current = this;
}

void Profiler::endFrame() {
    if (t_current != this) return;
    AYANA_ASSERT(m_at == 0, "a profile scope is still open at the end of the frame");
    t_current = nullptr;
    m_nodes[0].time = Clock::now() - m_nodes[0].start;
    m_frame.number = m_number;
    m_frame.ms = toMs(m_nodes[0].time);
    m_frame.entries.clear();
    m_frame.groupMs.fill(0.0);
    for (const Node& n : m_nodes) m_frame.groupMs[static_cast<usize>(n.group)] += toMs(n.time - n.inside);
    flatten(0, 0);
}

void Profiler::flatten(usize node, u32 depth) {
    // Children come after their parent in m_nodes, in the order they were first entered.
    for (usize i = node + 1; i < m_nodes.size(); ++i) {
        const Node& n = m_nodes[i];
        if (n.parent != node) continue;
        m_frame.entries.push_back({.name = n.name, .group = n.group, .depth = depth, .calls = n.calls, .ms = toMs(n.time)});
        flatten(i, depth + 1);
    }
}

void Profiler::enter(const char* name) { enter(name, m_nodes[m_at].group); }

void Profiler::enter(const char* name, ProfileGroup group) {
    usize at = 0;
    for (usize i = m_at + 1; i < m_nodes.size() && at == 0; ++i)
        if (m_nodes[i].parent == m_at && m_nodes[i].group == group && std::strcmp(m_nodes[i].name, name) == 0) at = i;
    if (at == 0) {
        at = m_nodes.size();
        m_nodes.push_back({.name = name, .group = group, .parent = m_at});
    }
    Node& n = m_nodes[at];
    ++n.calls;
    m_at = at;
    n.start = Clock::now();
}

void Profiler::leave() {
    Node& n = m_nodes[m_at];
    const Clock::duration spent = Clock::now() - n.start;
    n.time += spent;
    m_at = n.parent;
    m_nodes[m_at].inside += spent;
}

} // namespace ayana
