#include "Space.h"

#include <algorithm>
#include <cmath>

namespace ayana::audio {

namespace {
constexpr u32 kStep = 32; // frames between two looks at the settings
constexpr float kOpen = 20000.0f, kMuffled = 450.0f; // what a filter lets through, in Hz
constexpr float kMuffledGain = 0.45f;

// How much of the way to a target a glide of about `seconds` goes in `frames`.
float glide(float frames, float rate, float seconds) { return 1.0f - std::exp(-3.0f * frames / (rate * seconds)); }
// A one-pole low-pass filter's weight of the new sample.
float weight(float hertz, float rate) { return 1.0f - std::exp(-2.0f * 3.14159265f * hertz / rate); }

ma_node_vtable kVoice = {
    [](ma_node* node, const float** in, ma_uint32*, float** out, ma_uint32* frames) {
        reinterpret_cast<VoiceNode*>(node)->process(in[0], out[0], out[1], *frames);
    },
    nullptr, 1, 2, 0};
// Its tail sounds on when nothing comes in.
ma_node_vtable kEcho = {
    [](ma_node* node, const float** in, ma_uint32*, float** out, ma_uint32* frames) {
        reinterpret_cast<EchoNode*>(node)->process(in ? in[0] : nullptr, out[0], *frames);
    },
    nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT};
} // namespace

bool VoiceNode::init(ma_node_graph* graph, u32 channelCount, u32 sampleRate, float muffleNow, float echoNow) {
    channels = channelCount;
    rate = static_cast<float>(sampleRate);
    muffle = muffled = muffleNow;
    echo = sent = echoNow;
    const ma_uint32 in[] = {channels}, out[] = {channels, channels};
    ma_node_config config = ma_node_config_init();
    config.vtable = &kVoice;
    config.pInputChannels = in;
    config.pOutputChannels = out;
    return ma_node_init(graph, &config, nullptr, &base) == MA_SUCCESS;
}

void VoiceNode::process(const float* in, float* dry, float* wet, u32 frames) {
    const float muffleTo = muffle.load(std::memory_order_relaxed), echoTo = echo.load(std::memory_order_relaxed);
    const u32 filtered = std::min(channels, 2u);
    for (u32 from = 0; from < frames; from += kStep) {
        const u32 n = std::min(kStep, frames - from);
        const float part = glide(static_cast<float>(n), rate, 0.05f), wasMuffled = muffled, wasSent = sent;
        muffled += (muffleTo - muffled) * part;
        sent += (echoTo - sent) * part;
        if (std::abs(muffleTo - muffled) < 1e-4f) muffled = muffleTo;
        if (std::abs(echoTo - sent) < 1e-4f) sent = echoTo;
        const float* i = in + static_cast<usize>(from) * channels;
        float* d = dry + static_cast<usize>(from) * channels;
        float* w = wet + static_cast<usize>(from) * channels;
        const usize samples = static_cast<usize>(n) * channels;
        if (muffled == 0.0f && wasMuffled == 0.0f) {
            std::copy_n(i, samples, d);
            for (u32 c = 0; c < filtered; ++c) low[0][c] = low[1][c] = i[samples - channels + c]; // goes on from here
        } else {
            const float a = weight(kOpen * std::pow(kMuffled / kOpen, muffled), rate);
            const float g0 = std::pow(kMuffledGain, wasMuffled), g1 = std::pow(kMuffledGain, muffled);
            for (u32 f = 0; f < n; ++f) {
                const float g = g0 + (g1 - g0) * static_cast<float>(f + 1) / static_cast<float>(n);
                for (u32 c = 0; c < channels; ++c) {
                    const usize s = static_cast<usize>(f) * channels + c;
                    if (c >= filtered) {
                        d[s] = i[s] * g;
                        continue;
                    }
                    low[0][c] += (i[s] - low[0][c]) * a;
                    low[1][c] += (low[0][c] - low[1][c]) * a;
                    d[s] = low[1][c] * g;
                }
            }
        }
        if (sent == 0.0f && wasSent == 0.0f) {
            std::fill_n(w, samples, 0.0f);
            continue;
        }
        for (u32 f = 0; f < n; ++f) {
            const float g = wasSent + (sent - wasSent) * static_cast<float>(f + 1) / static_cast<float>(n);
            for (u32 c = 0; c < channels; ++c) {
                const usize s = static_cast<usize>(f) * channels + c;
                w[s] = d[s] * g;
            }
        }
    }
}

bool EchoNode::init(ma_node_graph* graph, u32 channelCount, u32 sampleRate) {
    m_channels = channelCount;
    m_rate = static_cast<float>(sampleRate);
    // Lengths without a common factor, so that no pitch rings.
    static constexpr u32 kLengths[kLines] = {1433, 1601, 1867, 2053, 2251, 2399, 2687, 2927}, kSpreads[kSpread] = {142, 379, 547};
    const auto sized = [&](Line& l, u32 length) {
        l.samples.assign(std::max<usize>(1, static_cast<usize>(static_cast<float>(length) * m_rate / 48000.0f)), 0.0f);
        l.at = 0;
        m_longest = std::max(m_longest, static_cast<u32>(l.samples.size()));
    };
    for (usize i = 0; i < kLines; ++i) sized(m_lines[i], kLengths[i]);
    for (usize i = 0; i < kSpread; ++i) sized(m_spread[i], kSpreads[i]);
    sized(m_wait, 576); // 12 ms until the first
    const ma_uint32 channels[] = {m_channels};
    ma_node_config config = ma_node_config_init();
    config.vtable = &kEcho;
    config.pInputChannels = channels;
    config.pOutputChannels = channels;
    return ma_node_init(graph, &config, nullptr, &base) == MA_SUCCESS;
}

void EchoNode::empty() {
    const auto silence = [](Line& l) {
        std::fill(l.samples.begin(), l.samples.end(), 0.0f);
        l.dull = 0.0f;
    };
    for (Line& l : m_lines) silence(l);
    for (Line& l : m_spread) silence(l);
    silence(m_wait);
    m_silent = 0;
    m_asleep = true;
}

void EchoNode::process(const float* in, float* out, u32 frames) {
    const usize samples = static_cast<usize>(frames) * m_channels;
    const float levelTo = level.load(std::memory_order_relaxed);
    if (clear.exchange(false) && !m_asleep) empty();
    if (levelTo == 0.0f && m_level == 0.0f) { // no zone: nothing to do
        if (!m_asleep) empty();
        std::fill_n(out, samples, 0.0f);
        return;
    }
    if (m_asleep) {
        bool any = false;
        for (usize i = 0; in && i < samples && !any; ++i) any = std::abs(in[i]) > 1e-5f;
        if (!any) {
            m_level = levelTo; // nothing sounds, so nothing can click
            m_seconds = seconds.load(std::memory_order_relaxed);
            m_brightness = brightness.load(std::memory_order_relaxed);
            std::fill_n(out, samples, 0.0f);
            return;
        }
        m_asleep = false;
    }
    const auto step = [](Line& l) { l.at = l.at + 1 == l.samples.size() ? 0 : l.at + 1; };
    for (u32 from = 0; from < frames; from += kStep) {
        const u32 n = std::min(kStep, frames - from);
        const float part = glide(static_cast<float>(n), m_rate, 0.15f), wasLevel = m_level;
        m_level += (levelTo - m_level) * part;
        if (std::abs(levelTo - m_level) < 1e-4f) m_level = levelTo;
        m_seconds += (seconds.load(std::memory_order_relaxed) - m_seconds) * part;
        m_brightness += (brightness.load(std::memory_order_relaxed) - m_brightness) * part;
        // Each delay loses as much a round as takes the whole to a thousandth (-60 dB) in `seconds`.
        float keep[kLines], mean = 0.0f;
        for (usize i = 0; i < kLines; ++i) {
            keep[i] = std::pow(10.0f, -3.0f * static_cast<float>(m_lines[i].samples.size()) / (std::max(m_seconds, 0.05f) * m_rate));
            mean += keep[i] * keep[i] / static_cast<float>(kLines);
        }
        const float bright = weight(900.0f * std::pow(16.0f, std::clamp(m_brightness, 0.0f, 1.0f)), m_rate);
        const float loud = std::sqrt(1.0f - mean); // a long echo lasts longer than a short one, but isn't louder
        float peak = 0.0f;
        for (u32 f = 0; f < n; ++f) {
            const usize s = static_cast<usize>(from + f) * m_channels;
            float x = 0.0f;
            if (in) x = m_channels > 1 ? (in[s] + in[s + 1]) * 0.5f : in[s];
            peak = std::max(peak, std::abs(x));
            std::swap(x, m_wait.samples[m_wait.at]);
            step(m_wait);
            for (Line& l : m_spread) { // all-pass filters: one click becomes many
                float& held = l.samples[l.at];
                const float y = held - 0.6f * x;
                held = x + 0.6f * y;
                x = y;
                step(l);
            }
            float back[kLines], sum = 0.0f;
            for (usize i = 0; i < kLines; ++i) {
                Line& l = m_lines[i];
                l.dull += (l.samples[l.at] - l.dull) * bright;
                back[i] = l.dull * keep[i];
                sum += back[i];
            }
            sum *= 2.0f / static_cast<float>(kLines);
            float left = 0.0f, right = 0.0f;
            for (usize i = 0; i < kLines; ++i) {
                Line& l = m_lines[i];
                (i % 2 ? right : left) += i & 2 ? -back[i] : back[i];
                l.samples[l.at] = back[i] - sum + (i & 4 ? -x : x);
                step(l);
            }
            peak = std::max({peak, std::abs(left), std::abs(right)});
            const float g = loud * (wasLevel + (m_level - wasLevel) * static_cast<float>(f + 1) / static_cast<float>(n));
            for (u32 c = 0; c < m_channels; ++c) out[s + c] = c > 1 ? 0.0f : m_channels == 1 ? (left + right) * 0.5f * g : (c ? right : left) * g;
        }
        m_silent = peak < 1e-5f ? m_silent + n : 0;
    }
    if (m_silent > m_longest * 2) empty();
}

} // namespace ayana::audio
