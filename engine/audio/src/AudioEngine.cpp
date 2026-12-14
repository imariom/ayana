#include "ayana/audio/AudioEngine.h"

#include "ayana/core/Log.h"

#include <miniaudio.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::audio {

namespace {
constexpr std::uintmax_t kStreamThreshold = 1024 * 1024; // files above 1 MB stream instead of decoding up front
}

struct AudioEngine::Impl {
    ma_engine engine{};
    bool initialized = false;
    bool noDevice = false;
    bool paused = false;
    u32 channels = 2;
    std::filesystem::path root;
    struct Sound {
        ma_sound sound{};
        std::string path;
        u64 order = 0; // start order, to drop the oldest one-shot when out of voices
        float volume = 1.0f; // its own gain, before its group's
        Group group = Group::Effects;
    };
    float groups[static_cast<usize>(Group::Count)] = {1.0f, 1.0f, 1.0f};
    float master = 1.0f;
    void applyVolume(Sound& s) {
        ma_sound_set_volume(&s.sound, s.volume * groups[static_cast<usize>(s.group)]);
    }
    std::unordered_map<u32, std::unique_ptr<Sound>> voices;
    std::unordered_set<std::string> failed; // paths that failed to load (logged once)
    u32 nextId = 1;
    u64 started = 0;

    std::filesystem::path resolve(std::string_view path) const {
        const std::filesystem::path p(path);
        return p.is_absolute() || root.empty() ? p : root / p;
    }

    void release(u32 id) {
        const auto it = voices.find(id);
        if (it == voices.end()) return;
        ma_sound_uninit(&it->second->sound);
        voices.erase(it);
    }

    // Makes room for one more voice by dropping the oldest non-looping one.
    bool makeRoom() {
        if (voices.size() < kMaxVoices) return true;
        u32 oldest = 0;
        u64 order = ~0ull;
        for (const auto& [id, s] : voices)
            if (!ma_sound_is_looping(&s->sound) && s->order < order) {
                order = s->order;
                oldest = id;
            }
        if (!oldest) return false;
        release(oldest);
        return true;
    }
};

AudioEngine::AudioEngine() : m(std::make_unique<Impl>()) {}
AudioEngine::~AudioEngine() { shutdown(); }

bool AudioEngine::init(const Options& options) {
    shutdown();
    ma_engine_config config = ma_engine_config_init();
    config.noDevice = options.noDevice ? MA_TRUE : MA_FALSE;
    config.channels = options.channels;
    config.sampleRate = options.sampleRate;
    const ma_result r = ma_engine_init(&config, &m->engine);
    if (r != MA_SUCCESS) {
        log::warn("Audio disabled: no output device ({})", ma_result_description(r));
        return false;
    }
    m->initialized = true;
    m->noDevice = options.noDevice;
    m->channels = ma_engine_get_channels(&m->engine);
    m->paused = false;
    return true;
}

void AudioEngine::shutdown() {
    if (!m || !m->initialized) return;
    for (auto& [id, s] : m->voices) ma_sound_uninit(&s->sound);
    m->voices.clear();
    ma_engine_uninit(&m->engine);
    m->initialized = false;
}

bool AudioEngine::initialized() const { return m->initialized; }

void AudioEngine::setAssetRoot(std::filesystem::path root) {
    m->root = std::move(root);
    m->failed.clear();
}

Voice AudioEngine::play(std::string_view path, const PlayParams& params) {
    if (!m->initialized || path.empty()) return {};
    const std::string key(path);
    if (m->failed.contains(key)) return {};
    if (!m->makeRoom()) {
        log::warn("Audio: all {} voices are busy (looping); '{}' not played", kMaxVoices, key);
        return {};
    }
    const std::filesystem::path file = m->resolve(path);
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(file, ec);
    if (ec) {
        log::error("Audio: can't open '{}'", key);
        m->failed.insert(key);
        return {};
    }
    auto s = std::make_unique<Impl::Sound>();
    const ma_uint32 flags = MA_SOUND_FLAG_NO_SPATIALIZATION |
                            (size > kStreamThreshold ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE);
    const ma_result r = ma_sound_init_from_file(&m->engine, file.string().c_str(), flags, nullptr, nullptr, &s->sound);
    if (r != MA_SUCCESS) {
        log::error("Audio: can't decode '{}' ({})", key, ma_result_description(r));
        m->failed.insert(key);
        return {};
    }
    s->volume = std::max(0.0f, params.volume);
    s->group = params.group < Group::Count ? params.group : Group::Effects;
    m->applyVolume(*s);
    ma_sound_set_pitch(&s->sound, std::max(0.01f, params.pitch));
    ma_sound_set_pan(&s->sound, std::clamp(params.pan, -1.0f, 1.0f));
    ma_sound_set_looping(&s->sound, params.loop ? MA_TRUE : MA_FALSE);
    s->path = key;
    s->order = m->started++;
    ma_sound_start(&s->sound);
    const u32 id = m->nextId++;
    if (m->nextId == 0) m->nextId = 1;
    m->voices.emplace(id, std::move(s));
    return {id};
}

void AudioEngine::stop(Voice voice) { m->release(voice.id); }

void AudioEngine::stopAll() {
    for (auto& [id, s] : m->voices) ma_sound_uninit(&s->sound);
    m->voices.clear();
}

void AudioEngine::invalidate(std::string_view path) {
    m->failed.erase(std::string(path));
    std::vector<u32> ids;
    for (const auto& [id, s] : m->voices)
        if (s->path == path) ids.push_back(id);
    for (u32 id : ids) m->release(id);
}

bool AudioEngine::isPlaying(Voice voice) const {
    const auto it = m->voices.find(voice.id);
    return it != m->voices.end() && !ma_sound_at_end(&it->second->sound);
}

void AudioEngine::setVolume(Voice voice, float volume) {
    if (const auto it = m->voices.find(voice.id); it != m->voices.end()) {
        it->second->volume = std::max(0.0f, volume);
        m->applyVolume(*it->second);
    }
}

void AudioEngine::setPitch(Voice voice, float pitch) {
    if (const auto it = m->voices.find(voice.id); it != m->voices.end())
        ma_sound_set_pitch(&it->second->sound, std::max(0.01f, pitch));
}

void AudioEngine::setGroupVolume(Group group, float volume) {
    if (group >= Group::Count) return;
    m->groups[static_cast<usize>(group)] = std::max(0.0f, volume);
    for (auto& [id, s] : m->voices)
        if (s->group == group) m->applyVolume(*s);
}

float AudioEngine::groupVolume(Group group) const {
    return group < Group::Count ? m->groups[static_cast<usize>(group)] : 0.0f;
}

float AudioEngine::masterVolume() const { return m->master; }

void AudioEngine::setPaused(bool paused) {
    if (!m->initialized || paused == m->paused) return;
    m->paused = paused;
    if (m->noDevice) return; // readFrames() is driven by the caller
    if (paused) ma_engine_stop(&m->engine);
    else ma_engine_start(&m->engine);
}

bool AudioEngine::paused() const { return m->paused; }

void AudioEngine::setMasterVolume(float volume) {
    m->master = std::max(0.0f, volume);
    if (m->initialized) ma_engine_set_volume(&m->engine, m->master);
}

void AudioEngine::update() {
    std::vector<u32> done;
    for (const auto& [id, s] : m->voices)
        if (ma_sound_at_end(&s->sound)) done.push_back(id);
    for (u32 id : done) m->release(id);
}

usize AudioEngine::activeVoices() const { return m->voices.size(); }

u64 AudioEngine::readFrames(float* out, u64 frameCount) {
    if (!m->initialized || !m->noDevice) return 0;
    if (m->paused) {
        std::fill(out, out + frameCount * m->channels, 0.0f);
        return frameCount;
    }
    ma_uint64 read = 0;
    ma_engine_read_pcm_frames(&m->engine, out, frameCount, &read);
    return read;
}

} // namespace ayana::audio
