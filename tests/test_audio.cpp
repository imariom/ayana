#include <ayana/audio/AudioEngine.h>
#include <ayana/core/Files.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ScriptSystem.h>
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

TEST_CASE("audio groups scale their voices; music crossfades and carries on; sources follow their volume (M3-G step 13)") {
    const auto tone = writeTone("ayana_test_group.wav", 0.05f);
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    a.setAssetRoot(tone.parent_path());
    const std::string clip = tone.filename().string();

    // The engine: a group's volume scales its voices, now and later; other groups don't change.
    const audio::Voice fx = a.play(clip, {.loop = true});
    const float full = peak(a, 1200);
    a.setGroupVolume(audio::Group::Effects, 0.5f);
    CHECK(peak(a, 1200) == doctest::Approx(full * 0.5f).epsilon(0.05));
    a.setGroupVolume(audio::Group::Music, 0.0f);
    CHECK(peak(a, 1200) == doctest::Approx(full * 0.5f).epsilon(0.05));
    a.stop(fx);
    a.setGroupVolume(audio::Group::Effects, 1.0f);
    a.setGroupVolume(audio::Group::Music, 1.0f);

    // Scripts: the music fades in, survives a second play of the same track, and fades out.
    scene::Scene s;
    const scene::EntityId speaker = s.create("Speaker");
    s.set<scene::AudioSource>(speaker, {.clip = clip, .loop = true, .playOnStart = true});
    scripting::ScriptSystem lua;
    lua.init(s, nullptr, nullptr, {}, &a);
    lua.startScripts();
    scene::PhysicsSystem2D physics;
    CHECK(a.activeVoices() == 1); // the speaker
    s.get<scene::AudioSource>(speaker)->volume = 0.0f;
    lua.runFrame(0.01f, physics); // its volume applies while it plays
    CHECK(peak(a, 1200) < 0.01f);
    lua.execute("music.play('" + clip + "', 1)");
    CHECK(a.activeVoices() == 2);
    lua.runFrame(0.5f, physics);
    const float half = peak(a, 1200);
    lua.runFrame(0.6f, physics);
    const float faded = peak(a, 1200);
    CHECK(half > 0.05f);
    CHECK(faded > half * 1.5f); // louder once the fade is done
    lua.execute("music.play('" + clip + "', 1)"); // the same track: no restart
    CHECK(a.activeVoices() == 2);
    lua.execute("audio.set_volume('master', 0.5)");
    CHECK(peak(a, 1200) == doctest::Approx(faded * 0.5f).epsilon(0.05));
    CHECK(a.groupVolume(audio::Group::Music) == doctest::Approx(0.5f)); // the engine's own master is left alone
    CHECK(a.masterVolume() == 1.0f);
    lua.execute("music.stop(0.2)");
    lua.runFrame(0.3f, physics);
    CHECK(a.activeVoices() == 1); // the faded track is stopped
    lua.shutdown();
    CHECK(a.groupVolume(audio::Group::Music) == 1.0f); // the game's volumes end with it
}

TEST_CASE("audio plays sounds from a packaged game's pack file") {
    const auto shortTone = writeTone("ayana_pack_short.wav", 0.1f);
    const auto longTone = writeTone("ayana_pack_long.wav", 15.0f); // above 1 MB: streamed
    const auto pack = std::filesystem::temp_directory_path() / "ayana_audio_test.pak";
    std::string error;
    REQUIRE(writePack(pack, {{"Assets/short.wav", shortTone}, {"Assets/long.wav", longTone}}, error));
    REQUIRE(mountPack(pack, error));
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    a.setAssetRoot(pack / "Assets");
    const audio::Voice v = a.play("short.wav");
    REQUIRE(v.valid());
    CHECK(peak(a, 2400) > 0.2f);
    peak(a, 4800);
    a.update();
    CHECK_FALSE(a.isPlaying(v));
    const audio::Voice streamed = a.play("long.wav");
    REQUIRE(streamed.valid());
    CHECK(peak(a, 48000) > 0.2f);
    CHECK(a.isPlaying(streamed));
    CHECK_FALSE(a.play("missing.wav").valid());
}
