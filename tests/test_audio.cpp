#include <ayana/audio/AudioEngine.h>
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace ayana;

namespace {

// Writes a mono 16-bit sine WAV.
std::filesystem::path writeTone(const char* name, float seconds, int rate = 48000) {
    const auto path = std::filesystem::temp_directory_path() / name;
    const u32 frames = static_cast<u32>(seconds * static_cast<float>(rate));
    std::vector<i16> pcm(frames);
    for (u32 i = 0; i < frames; ++i)
        pcm[i] = static_cast<i16>(std::sin(2.0 * 3.14159265 * 440.0 * i / rate) * 16000.0);
    std::ofstream f(path, std::ios::binary);
    auto u32le = [&](u32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16le = [&](u16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const u32 bytes = frames * 2;
    f.write("RIFF", 4);
    u32le(36 + bytes);
    f.write("WAVEfmt ", 8);
    u32le(16);
    u16le(1); // PCM
    u16le(1); // mono
    u32le(static_cast<u32>(rate));
    u32le(static_cast<u32>(rate) * 2);
    u16le(2);
    u16le(16);
    f.write("data", 4);
    u32le(bytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), bytes);
    return path;
}

float peak(audio::AudioEngine& a, u64 frames) {
    std::vector<float> buf(frames * 2);
    a.readFrames(buf.data(), frames);
    float p = 0.0f;
    for (float s : buf) p = std::max(p, std::abs(s));
    return p;
}

audio::AudioEngine::Options silent() {
    audio::AudioEngine::Options o;
    o.noDevice = true;
    return o;
}

} // namespace

TEST_CASE("audio plays a sound to the end and frees the voice") {
    const auto file = writeTone("ayana_test_tone.wav", 0.1f);
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    a.setAssetRoot(file.parent_path());
    const audio::Voice v = a.play(file.filename().string());
    REQUIRE(v.valid());
    CHECK(a.isPlaying(v));
    CHECK(peak(a, 2400) > 0.2f);  // 50 ms in: the tone is audible
    peak(a, 4800);                 // past the end
    a.update();
    CHECK_FALSE(a.isPlaying(v));
    CHECK(a.activeVoices() == 0);
    a.stop(v); // stale handle: no-op
}

TEST_CASE("audio pause, stop, loop and volume") {
    const auto file = writeTone("ayana_test_loop.wav", 0.05f);
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    const audio::Voice loop = a.play(file.string(), {.volume = 0.5f, .loop = true});
    REQUIRE(loop.valid());
    peak(a, 4800); // 0.1 s: twice the file's length
    a.update();
    CHECK(a.isPlaying(loop)); // looping keeps it alive
    const float half = peak(a, 1200);
    CHECK(half > 0.1f);
    CHECK(half < 0.35f); // about 16000 / 32768 * 0.5
    a.setPaused(true);
    CHECK(peak(a, 1200) == 0.0f);
    a.setPaused(false);
    a.stopAll();
    CHECK(a.activeVoices() == 0);
    CHECK(peak(a, 1200) == 0.0f);
}

TEST_CASE("audio reports missing files once and caps voices") {
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    CHECK_FALSE(a.play("does/not/exist.wav").valid());
    CHECK_FALSE(a.play("does/not/exist.wav").valid()); // remembered, not logged again
    const auto file = writeTone("ayana_test_short.wav", 0.5f);
    for (usize i = 0; i < audio::AudioEngine::kMaxVoices + 10; ++i) CHECK(a.play(file.string()).valid());
    CHECK(a.activeVoices() == audio::AudioEngine::kMaxVoices); // oldest one-shots were dropped
}
