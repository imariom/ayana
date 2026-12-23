#pragma once

#include "ayana/core/Types.h"

#include <miniaudio.h>

#include <atomic>
#include <vector>

// The two nodes in miniaudio's graph that give a sound its surroundings (TODO 5.15, D-366). The game sets their targets from its
// thread; they glide to them on the mixer's, so nothing clicks. Both nodes stay where they are in memory while the graph has them.
namespace ayana::audio {

// One for each voice: what's behind a wall loses its highs and some of its loudness, and a part goes on to the echo.
struct VoiceNode {
    ma_node_base base{}; // first: miniaudio sees only this
    std::atomic<float> muffle{0.0f}, echo{0.0f};
    float muffled = 0.0f, sent = 0.0f; // where they are now, on their way there
    float low[2][2] = {};              // two filters one after the other, for each channel
    u32 channels = 2;
    float rate = 48000.0f;

    bool init(ma_node_graph* graph, u32 channelCount, u32 sampleRate, float muffleNow, float echoNow);
    void process(const float* in, float* dry, float* wet, u32 frames);
};

// One for all: a room's many late echoes, from eight delays that feed each other (a feedback delay network).
struct EchoNode {
    ma_node_base base{};
    std::atomic<float> level{0.0f}, seconds{1.5f}, brightness{0.5f};
    std::atomic<bool> clear{false};

    bool init(ma_node_graph* graph, u32 channelCount, u32 sampleRate);
    void process(const float* in, float* out, u32 frames);

private:
    static constexpr usize kLines = 8, kSpread = 3;
    struct Line {
        std::vector<float> samples;
        usize at = 0;
        float dull = 0.0f; // the filter in its loop
    };
    Line m_lines[kLines], m_spread[kSpread], m_wait;
    float m_level = 0.0f, m_seconds = 1.5f, m_brightness = 0.5f;
    u32 m_channels = 2, m_longest = 0, m_silent = 0;
    float m_rate = 48000.0f;
    bool m_asleep = true;
    void empty();
};

} // namespace ayana::audio
