#pragma once

#include "ayana/core/Types.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Audio playback on miniaudio, behind an engine API (no miniaudio types leak).

namespace ayana::audio {

// A playing sound. 0 = none. Stale handles are safe to use (they do nothing).
struct Voice {
    u32 id = 0;
    bool valid() const { return id != 0; }
    friend bool operator==(Voice a, Voice b) = default;
};

// Volume groups (M3-G step 13, D-185): every voice is in one, and a group's volume scales its voices (a settings
// menu's sliders). The master volume scales everything.
enum class Group : u8 { Effects, Music, Voice, Count };

struct PlayParams {
    float volume = 1.0f; // linear gain
    float pitch = 1.0f;  // playback rate
    float pan = 0.0f;    // -1 left .. 1 right
    bool loop = false;
    Group group = Group::Effects;
    float muffle = 0.0f; // 0 open .. 1 behind a wall (D-366)
    float echo = 0.0f;   // how much of it goes to the echo
};

// The one echo there is: where the listener is now (D-366).
struct Echo {
    float level = 0.0f; // 0 none .. 1 as loud as the sound itself
    float seconds = 1.5f; // until it's a thousandth as loud
    float brightness = 0.5f; // 0 dull .. 1 bright
    friend bool operator==(const Echo&, const Echo&) = default;
};

// What a sound file holds, for an editor to show. Reads all of it, so call it off the main thread.
struct AudioDescription {
    float seconds = 0.0f;
    u32 channels = 0, sampleRate = 0;
    std::vector<float> peaks; // the loudest sample (0..1) in each of `buckets` equal parts
};
std::optional<AudioDescription> describeAudio(const std::filesystem::path& file, usize buckets);

class AudioEngine {
public:
    struct Options {
        bool noDevice = false; // mix without an output device (tests); pull with readFrames()
        u32 sampleRate = 48000;
        u32 channels = 2;
    };

    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    // Returns false (and stays a silent no-op) if no audio device is available.
    bool init(const Options& options);
    bool init() { return init(Options{}); }
    void shutdown();
    bool initialized() const;

    // Relative paths ("Audio/coin.wav") resolve against this folder.
    void setAssetRoot(std::filesystem::path root);
    // Or this says where one is (a project with packages has several folders).
    void setAssetFinder(std::function<std::filesystem::path(std::string_view)> finder);

    // Starts a sound (WAV, FLAC, MP3). Short files are decoded up front, long ones streamed.
    Voice play(std::string_view path, const PlayParams& params = {});
    void stop(Voice voice);
    void stopAll();
    // Stops voices playing `path` and forgets that a load failed, so a changed file is read again.
    void invalidate(std::string_view path);
    bool isPlaying(Voice voice) const;
    void setVolume(Voice voice, float volume); // the voice's own gain; its group's volume still applies
    void setPitch(Voice voice, float pitch);
    void setPan(Voice voice, float pan); // -1 left .. 1 right
    void setMuffle(Voice voice, float muffle); // these three glide to the new value
    void setEcho(Voice voice, float amount);
    void setEcho(const Echo& echo);
    void setGroupVolume(Group group, float volume);
    float groupVolume(Group group) const;

    // Pauses / resumes every voice (Play mode pause).
    void setPaused(bool paused);
    bool paused() const;
    void setMasterVolume(float volume);
    float masterVolume() const;

    // Frees voices that finished. Call once per frame.
    void update();
    usize activeVoices() const;

    // No-device mode only: mixes `frameCount` frames into `out` (interleaved
    // float, `channels` per frame). Returns the frames produced.
    u64 readFrames(float* out, u64 frameCount);

    static constexpr usize kMaxVoices = 64;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace ayana::audio
