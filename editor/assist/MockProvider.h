#pragma once

// The mock AI provider (M3-B1, D-199): scripted, no network, no consent needed. "Create a cube called Crate at
// (2, 0, 0)" runs the real loop: it reads the scene, proposes a real Proposal and answers what the user decided. The
// other example requests get scripted text, captioned as examples. Tests and the editor checks use it; Assist uses it
// until a provider is picked.

#include "Provider.h"

#include <array>
#include <deque>

namespace ayana::editor::assist {

inline constexpr std::array<const char*, 5> kMockExamplePrompts = {
    "Create a cube called Crate at (2, 0, 0)",
    "Add a flickering torch light",
    "Why isn't my player jumping?",
    "Write a script that collects coins",
    "Make a coin pickup with Flow, in C#",
};

class MockProvider final : public IAIProvider {
public:
    // eventsPerPoll: how many events one poll() hands over (0: all), so the reply streams in like a real one.
    explicit MockProvider(usize eventsPerPoll = 0) : m_eventsPerPoll(eventsPerPoll) {}

    std::string name() const override { return "Mock"; }
    std::string model() const override { return {}; }
    bool sendsProjectData() const override { return false; }

    void start(const ProviderRequest& request) override;
    void cancel() override { m_queue.clear(); }
    bool busy() const override { return !m_queue.empty(); }
    std::vector<ProviderEvent> poll() override;

    // The requests it was sent, for tests.
    const std::vector<ProviderRequest>& requests() const { return m_requests; }

private:
    void say(std::string_view text);
    void call(const std::string& tool, Json input);
    void done(ProviderEvent::Stop stop);

    usize m_eventsPerPoll;
    std::deque<ProviderEvent> m_queue;
    std::vector<ProviderRequest> m_requests;
    u64 m_nextCall = 1;
};

} // namespace ayana::editor::assist
