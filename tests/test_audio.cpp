#include <ayana/audio/AudioEngine.h>
#include <ayana/audio/Placement.h>
#include <ayana/core/Files.h>
#include <ayana/scene/PhysicsSystem2D.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/Sound.h>
#include <ayana/scripting/ScriptSystem.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <utility>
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

TEST_CASE("audio: a file's length, channels and waveform can be read without playing it") {
    const auto file = writeTone("ayana_describe.wav", 0.5f, 22050);
    const auto d = audio::describeAudio(file, 40);
    REQUIRE(d);
    CHECK(d->seconds == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(d->channels == 1);
    CHECK(d->sampleRate == 22050);
    REQUIRE(d->peaks.size() == 40);
    for (const float p : d->peaks) CHECK(p == doctest::Approx(16000.0f / 32768.0f).epsilon(0.05));
    std::filesystem::remove(file);
    CHECK_FALSE(audio::describeAudio(file, 40));
}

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

namespace {
struct Sides {
    float left = 0.0f, right = 0.0f;
};
Sides sides(audio::AudioEngine& a, u64 frames = 1200) {
    std::vector<float> buf(frames * 2);
    a.readFrames(buf.data(), frames);
    Sides out;
    for (usize i = 0; i < buf.size(); i += 2) {
        out.left = std::max(out.left, std::abs(buf[i]));
        out.right = std::max(out.right, std::abs(buf[i + 1]));
    }
    return out;
}
} // namespace

TEST_CASE("placed sounds: volume by distance, side by direction (D-209)") {
    using audio::place;
    for (const audio::Falloff falloff : {audio::Falloff::Linear, audio::Falloff::Natural}) {
        const audio::Range r{.inner = 2.0f, .outer = 10.0f, .falloff = falloff};
        CHECK(place(0.0f, 0.0f, r).gain == 1.0f);
        CHECK(place(2.0f, 0.0f, r).gain == 1.0f);
        CHECK(place(10.0f, 0.0f, r).gain == 0.0f);
        CHECK(place(1000.0f, 0.0f, r).gain == 0.0f);
        float last = 1.0f;
        for (float d = 2.0f; d <= 10.0f; d += 0.25f) { // no jumps, never louder further away
            const float g = place(d, 0.0f, r).gain;
            CHECK(g <= last);
            CHECK(last - g < 0.15f);
            last = g;
        }
    }
    const audio::Range linear{.inner = 2.0f, .outer = 10.0f, .falloff = audio::Falloff::Linear};
    CHECK(place(6.0f, 0.0f, linear).gain == doctest::Approx(0.5f));
    CHECK(place(6.0f, 0.0f, {.inner = 2.0f, .outer = 10.0f, .falloff = audio::Falloff::Natural}).gain < 0.5f);

    CHECK(place(5.0f, 5.0f, linear).pan == doctest::Approx(0.8f));
    CHECK(place(5.0f, -5.0f, linear).pan == doctest::Approx(-0.8f));
    CHECK(place(5.0f, 0.0f, linear).pan == 0.0f);  // ahead, behind or above
    CHECK(place(0.2f, 0.2f, linear).pan == doctest::Approx(0.08f)); // right here: almost in the middle
    // Pan Strength (D-273): one ear only at 1, always the middle at 0, and nothing outside 0 to 1.
    for (const auto& [strength, pan] : {std::pair{1.0f, 1.0f}, {0.5f, 0.5f}, {0.0f, 0.0f}, {3.0f, 1.0f}, {-1.0f, 0.0f}}) {
        audio::Range r = linear;
        r.panStrength = strength;
        CHECK(place(5.0f, 5.0f, r).pan == doctest::Approx(pan));
        CHECK(place(5.0f, -5.0f, r).pan == doctest::Approx(-pan));
    }
    CHECK(place(0.0f, 0.0f, {.inner = 0.0f, .outer = 0.0f}).gain == 1.0f); // nothing divides by zero
    CHECK(place(1.0f, 1.0f, {.inner = 0.0f, .outer = 0.0f}).gain == 0.0f);
    CHECK(place(std::nanf(""), 0.0f, linear).gain == 0.0f);
}

TEST_CASE("placed sounds: an Audio Source is heard from the listener, or from the camera (D-209)") {
    const auto tone = writeTone("ayana_test_place.wav", 0.05f);
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    a.setAssetRoot(tone.parent_path());
    scene::Scene s;
    const scene::EntityId camera = s.create("Camera");
    s.set<scene::CameraComponent>(camera, {.mode = scene::CameraComponent::Mode::Orthographic2D});
    s.transform(camera).position = {0.0f, 0.0f, 50.0f}; // 2D: its depth doesn't count
    const scene::EntityId speaker = s.create("Speaker");
    scene::AudioSource source;
    source.clip = tone.filename().string();
    source.loop = true;
    source.space = scene::SoundSpace::Position2D;
    source.nearDistance = 1.0f;
    source.farDistance = 10.0f;
    source.falloff = scene::SoundFalloff::Linear;
    s.set<scene::AudioSource>(speaker, source);
    s.transform(speaker).position = {5.0f, 0.0f, 0.0f};
    scripting::ScriptSystem scripts;
    scripts.init(s, nullptr, nullptr, {}, &a);
    scripts.startScripts();
    scene::PhysicsSystem2D physics;
    const auto hear = [&](math::vec3 at) {
        s.transform(speaker).position = at;
        scripts.runFrame(0.01f, physics);
        (void)sides(a); // the mixer glides to a new volume
        return sides(a);
    };

    const Sides first = sides(a); // already placed when it starts, before the first frame
    CHECK(first.right > first.left * 2.0f);
    const Sides right = hear({5.0f, 0.0f, 0.0f});
    CHECK(right.right > right.left * 2.0f);
    const Sides left = hear({-5.0f, 0.0f, 0.0f});
    CHECK(left.left == doctest::Approx(right.right).epsilon(0.05));
    CHECK(left.left > left.right * 2.0f);
    const Sides here = hear({0.0f, 0.0f, 0.0f});
    CHECK(here.left == doctest::Approx(here.right).epsilon(0.02));
    CHECK(right.right == doctest::Approx(here.right * 5.0f / 9.0f).epsilon(0.05)); // 4 of the 9 units it fades over
    CHECK(hear({8.0f, 0.0f, 0.0f}).right < right.right);
    const Sides gone = hear({12.0f, 0.0f, 0.0f});
    CHECK(gone.right < 0.001f);

    // A listener on another object takes over from the camera; switched off, it's the camera again.
    const scene::EntityId player = s.create("Player");
    s.set<scene::AudioListener>(player);
    s.transform(player).position = {14.0f, 0.0f, 0.0f};
    CHECK(s.audioListener() == player);
    const Sides fromPlayer = hear({12.0f, 0.0f, 0.0f});
    CHECK(fromPlayer.left > fromPlayer.right * 2.0f);
    s.get<scene::AudioListener>(player)->enabled = false;
    CHECK(s.audioListener() == camera);
    CHECK(hear({12.0f, 0.0f, 0.0f}).left < 0.001f);

    // 3D: depth counts, and sides are the listener's own.
    s.get<scene::AudioListener>(player)->enabled = true;
    s.transform(player).position = {0.0f, 0.0f, 0.0f};
    s.get<scene::AudioSource>(speaker)->space = scene::SoundSpace::Position3D;
    const Sides ahead = hear({0.0f, 0.0f, -5.0f});
    CHECK(ahead.left == doctest::Approx(ahead.right).epsilon(0.02));
    CHECK(ahead.left == doctest::Approx(here.left * 5.0f / 9.0f).epsilon(0.05));
    s.transform(player).rotation = math::quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::radians(90.0f)); // now facing -x
    const Sides turned = hear({0.0f, 0.0f, -5.0f});
    CHECK(turned.right > turned.left * 2.0f);

    // Everywhere: its own pan, wherever it is.
    s.get<scene::AudioSource>(speaker)->space = scene::SoundSpace::Everywhere;
    s.get<scene::AudioSource>(speaker)->pan = -1.0f;
    const Sides flat = hear({500.0f, 0.0f, 0.0f});
    CHECK(flat.left == doctest::Approx(here.left).epsilon(0.05));
    CHECK(flat.right < 0.001f);
    scripts.shutdown();
}

// --- Sound with space (TODO 5.15, D-366) ---------------------------------------------------------------------------------------

namespace {
float loudness(const std::vector<float>& s, usize from, usize to) { // of the left channel, in frames
    double sum = 0.0;
    for (usize i = from; i < to; ++i) sum += static_cast<double>(s[i * 2]) * s[i * 2];
    return static_cast<float>(std::sqrt(sum / static_cast<double>(to - from)));
}
// White noise as a mono 16-bit WAV.
std::filesystem::path writeNoise(const char* name, float seconds) {
    const auto path = writeTone(name, seconds);
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(44);
    u32 state = 1;
    for (u32 i = 0; i < static_cast<u32>(seconds * 48000.0f); ++i) {
        state = state * 1664525u + 1013904223u;
        const i16 v = static_cast<i16>(static_cast<i32>(state >> 17) - 16384);
        f.write(reinterpret_cast<const char*>(&v), 2);
    }
    return path;
}
} // namespace

TEST_CASE("sound with space: an echo lasts as long as it says, isn't louder for being longer, and is silent without a zone") {
    const auto burst = writeNoise("ayana_test_echo.wav", 0.5f);
    const auto recorded = [&](audio::Echo echo, float send, float muffle = 0.0f) {
        audio::AudioEngine a;
        REQUIRE(a.init(silent()));
        a.setEcho(echo);
        a.play(burst.string(), {.muffle = muffle, .echo = send});
        std::vector<float> out(48000 * 3 * 2);
        for (usize at = 0; at < 48000 * 3; at += 800) a.readFrames(out.data() + at * 2, 800); // as a device does, in pieces
        for (const float s : out) REQUIRE(std::isfinite(s));
        return out;
    };
    const auto dry = recorded({}, 1.0f), wet = recorded({.level = 1.0f, .seconds = 1.0f}, 1.0f), unsent = recorded({.level = 1.0f}, 0.0f);
    CHECK(dry == unsent);
    CHECK(loudness(dry, 24100, 144000) == 0.0f);
    std::vector<float> only(wet.size());
    for (usize i = 0; i < only.size(); ++i) only[i] = wet[i] - dry[i];
    const float sound = loudness(dry, 12000, 24000), full = loudness(only, 18000, 24000);
    MESSAGE("echo at its fullest: ", full / sound, " of the sound");
    CHECK(full > sound * 0.4f);
    CHECK(full < sound * 1.3f);
    CHECK(loudness(only, 0, 480) < sound * 0.01f); // it begins later than the sound
    const float half = loudness(only, 47000, 49000), later = loudness(only, 71000, 73000); // half a second and one after the end
    CHECK(half < full * 0.06f); // -30 dB is 0.032, and the highs go sooner
    CHECK(half > full * 0.002f);
    CHECK(later < half * 0.06f);
    const auto lasting = [&](float seconds, float brightness) {
        const auto r = recorded({.level = 1.0f, .seconds = seconds, .brightness = brightness}, 1.0f);
        for (usize at = 143000; at > 24000; at -= 1000)
            if (loudness(r, at, at + 1000) > sound * 0.01f) return static_cast<float>(at - 24000) / 48000.0f;
        return 0.0f;
    };
    const float small = lasting(0.4f, 0.5f), hall = lasting(1.5f, 0.5f), dull = lasting(1.5f, 0.0f);
    MESSAGE("heard for ", small, " s of 0.4, ", hall, " s of 1.5, ", dull, " s dull");
    CHECK(small < 0.45f);
    CHECK(hall > small * 2.0f);
    CHECK(dull < hall);
    CHECK(loudness(recorded({.level = 1.0f, .seconds = 4.0f}, 1.0f), 18000, 24000) < sound * 2.0f);

    // Muffled: quieter, and the highs more than the rest.
    const auto rough = [](const std::vector<float>& s) { // how much changes from one sample to the next
        double sum = 0.0;
        for (usize i = 12000; i < 24000; ++i) sum += std::abs(s[i * 2] - s[i * 2 - 2]);
        return static_cast<float>(sum / 12000.0);
    };
    const auto behind = recorded({}, 0.0f, 1.0f);
    CHECK(loudness(behind, 12000, 24000) < sound * 0.3f);
    CHECK(loudness(behind, 12000, 24000) > sound * 0.01f);
    CHECK(rough(behind) / loudness(behind, 12000, 24000) < rough(dry) / sound * 0.3f);
}

TEST_CASE("sound with space: muffling and echoes come and go without a click, and stopping everything stops the echo") {
    const auto tone = writeTone("ayana_test_glide.wav", 0.5f); // 220 whole waves: it loops smoothly
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    const audio::Voice v = a.play(tone.string(), {.loop = true});
    std::vector<float> out(480 * 2);
    float last = 0.0f, jump = 0.0f, loudest = 0.0f, quietest = 1.0f;
    for (int i = 0; i < 300; ++i) {
        if (i == 50) a.setMuffle(v, 1.0f);
        if (i == 100) a.setMuffle(v, 0.0f);
        if (i == 150) a.setEcho(v, 1.0f), a.setEcho(audio::Echo{.level = 1.0f});
        if (i == 200) a.setEcho(audio::Echo{.level = 0.2f, .seconds = 5.0f, .brightness = 1.0f});
        if (i == 250) a.setEcho(audio::Echo{});
        a.readFrames(out.data(), 480);
        float most = 0.0f;
        for (usize f = 0; f < 480; ++f) {
            if (i > 0) jump = std::max(jump, std::abs(out[f * 2] - last));
            last = out[f * 2];
            most = std::max(most, std::abs(last));
        }
        if (i > 0 && i < 150) loudest = std::max(loudest, most), quietest = std::min(quietest, most);
    }
    CHECK(quietest < loudest * 0.4f);
    CHECK(jump < loudest * 0.0576f * 2.2f); // a wave of 440 Hz itself goes 0.0576 of its height a sample; with its echo up to twice
    a.setEcho(audio::Echo{.level = 1.0f, .seconds = 10.0f});
    for (int i = 0; i < 50; ++i) a.readFrames(out.data(), 480);
    a.stopAll();
    a.readFrames(out.data(), 480);
    CHECK(loudness(out, 0, 480) == 0.0f);
}

TEST_CASE("sound with space: an Audio Zone's shape, fade and priority") {
    using scene::AudioZone;
    scene::Scene s;
    const scene::EntityId hall = s.create("Hall");
    s.set<AudioZone>(hall, {.size = {10, 4, 6}, .fade = 2, .echo = 0.8f, .echoSeconds = 3, .brightness = 1, .muffle = 0});
    s.transform(hall).position = {100, 0, 0};
    s.transform(hall).scale = {2, 1, 1};
    s.transform(hall).rotation = math::quat::fromAxisAngle({0, 1, 0}, math::radians(90.0f)); // its long side along z now
    const auto w = [&](math::vec3 at) { return scene::zoneWeight(s, hall, at); };
    CHECK(w({100, 0, 9.9f}) == 1.0f);
    CHECK(w({100, 1.9f, 0}) == 1.0f);
    CHECK(w({104, 0, 0}) == doctest::Approx(0.5f)); // half its fade away, whatever its scale
    CHECK(w({105.1f, 0, 0}) == 0.0f);
    CHECK(w({100, 0, 12.1f}) == 0.0f);
    CHECK(w({std::nanf(""), 0, 0}) == 0.0f);
    s.get<AudioZone>(hall)->shape = scene::AudioZoneShape::Ball;
    s.get<AudioZone>(hall)->radius = 1;
    CHECK(w({101.9f, 0, 0}) == 1.0f);
    CHECK(w({100, 3, 0}) == doctest::Approx(0.5f));
    s.transform(hall) = {};
    s.get<AudioZone>(hall)->shape = scene::AudioZoneShape::Rectangle2D;
    CHECK(w({4, 1, 50}) == 1.0f); // depth doesn't count

    CHECK(scene::surroundingsAt(s, {0, 0, 0}).echo == doctest::Approx(0.8f));
    CHECK(scene::surroundingsAt(s, {0, 0, 0}).echoSeconds == doctest::Approx(3.0f));
    CHECK(scene::surroundingsAt(s, {6, 0, 0}).echo == doctest::Approx(0.4f));
    CHECK(scene::surroundingsAt(s, {6, 0, 0}).echoSeconds == doctest::Approx(3.0f)); // quieter, but the same hall
    CHECK(scene::surroundingsAt(s, {60, 0, 0}).echo == 0.0f);
    const scene::EntityId pool = s.create("Pool");
    s.set<AudioZone>(pool, {.size = {2, 2, 2}, .fade = 0, .echo = 0, .muffle = 0.7f, .priority = 1});
    CHECK(scene::surroundingsAt(s, {0, 0, 0}).echo == 0.0f);
    CHECK(scene::surroundingsAt(s, {0, 0, 0}).muffle == doctest::Approx(0.7f));
    CHECK(scene::surroundingsAt(s, {2, 0, 0}).echo == doctest::Approx(0.8f));
    s.get<AudioZone>(pool)->priority = -1;
    CHECK(scene::surroundingsAt(s, {0, 0, 0}).muffle == 0.0f);
    s.get<AudioZone>(hall)->enabled = false;
    CHECK(scene::surroundingsAt(s, {0, 0, 0}).muffle == doctest::Approx(0.7f));
}

TEST_CASE("sound with space: walls between a sound and who hears it, in 3D and 2D, and through the scripts' frame") {
    scene::Scene s;
    const auto box = [&](const char* name, math::vec3 at, math::vec3 size) {
        const scene::EntityId e = s.create(name);
        s.set<scene::Collider3D>(e, {.size = size});
        s.transform(e).position = at;
        return e;
    };
    const scene::EntityId player = s.create("Player"), ears = s.create("Ears", player), radio = box("Radio", {0, 0, -8}, {1, 1, 1});
    s.set<scene::Collider3D>(player, {.shape = scene::ColliderShape3D::Capsule});
    s.set<scene::AudioListener>(ears);
    s.transform(ears).position = {0, 0.5f, 1};
    const scene::EntityId wall = box("Wall", {0, 0, -4}, {4, 4, 0.2f});
    auto physics = scene::createPhysics3D();
    if (!physics) return; // a build without 3D physics
    physics->start(s, {});
    CHECK(scene::wallBetween(s, physics.get(), radio, ears));
    CHECK_FALSE(scene::wallBetween(s, nullptr, radio, ears));
    s.transform(wall).position = {20, 0, -4};
    physics->syncTransform(s, wall);
    CHECK_FALSE(scene::wallBetween(s, physics.get(), radio, ears)); // the player's own body is in the way, and doesn't count
    physics->stop(s);

    scene::Scene flat;
    const scene::EntityId camera = flat.create("Camera"), bell = flat.create("Bell"), block = flat.create("Block");
    flat.set<scene::CameraComponent>(camera, {.mode = scene::CameraComponent::Mode::Orthographic2D});
    flat.transform(camera).position = {0, 0, 50};
    flat.transform(bell).position = {6, 0, 0};
    flat.transform(block).position = {3, 0, 0};
    flat.set<scene::Collider2D>(block, {});
    flat.set<scene::AudioSource>(bell, {.clip = writeTone("ayana_test_wall.wav", 0.5f).string(), .loop = true, .space = scene::SoundSpace::Position2D, .wallMuffle = 1.0f});
    audio::AudioEngine a;
    REQUIRE(a.init(silent()));
    scripting::ScriptSystem scripts;
    scene::PhysicsSystem2D world;
    world.start(flat);
    scripts.init(flat, &world, nullptr, {}, &a);
    scripts.startScripts();
    const auto hear = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            scripts.runFrame(1.0f / 60.0f, world);
            (void)sides(a, 800);
        }
        return sides(a, 800).right;
    };
    const float behind = hear(30);
    CHECK(flat.get<scene::AudioSource>(bell)->behind == 1.0f);
    flat.info(block).active = false;
    (void)hear(5);
    const float way = flat.get<scene::AudioSource>(bell)->behind;
    CHECK(way > 0.0f);
    CHECK(way < 1.0f);
    CHECK(hear(30) > behind * 2.0f);
    flat.get<scene::AudioSource>(bell)->wallMuffle = 0.0f;
    flat.info(block).active = true;
    const float open = hear(30);
    CHECK(open > behind * 2.0f);

    // A zone around the camera makes it echo, and the echo ends with the game.
    const scene::EntityId cave = flat.create("Cave");
    flat.set<scene::AudioZone>(cave, {.shape = scene::AudioZoneShape::Rectangle2D, .echo = 1.0f, .echoSeconds = 5.0f});
    (void)hear(60);
    flat.get<scene::AudioSource>(bell)->enabled = false;
    a.stop({flat.get<scene::AudioSource>(bell)->voice});
    CHECK(hear(5) > open * 0.05f);
    flat.get<scene::AudioZone>(cave)->enabled = false;
    CHECK(hear(60) < 0.0001f);
    scripts.shutdown();
}

TEST_CASE("sound with space: cost" * doctest::skip()) {
    const auto noise = writeNoise("ayana_test_cost.wav", 2.0f);
    for (const int mode : {0, 1, 2}) {
        audio::AudioEngine a;
        REQUIRE(a.init(silent()));
        if (mode == 2) a.setEcho(audio::Echo{.level = 1.0f});
        for (int i = 0; i < 64; ++i) a.play(noise.string(), {.loop = true, .muffle = mode ? 0.5f : 0.0f, .echo = mode ? 1.0f : 0.0f});
        std::vector<float> out(480 * 2);
        for (int i = 0; i < 20; ++i) a.readFrames(out.data(), 480);
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 500; ++i) a.readFrames(out.data(), 480);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 500.0;
        MESSAGE("64 voices, ", (mode == 0 ? "as they are" : mode == 1 ? "muffled" : "muffled, with an echo"), ": ", ms, " ms for each 10 ms of sound");
    }
}
