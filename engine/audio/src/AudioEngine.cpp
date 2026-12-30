#include "ayana/audio/AudioEngine.h"

#include "Space.h"

#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"

#include <optional>
#include <memory>
#include <cstring>
#include <miniaudio.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::audio {

namespace {
constexpr std::uintmax_t kStreamThreshold = 1024 * 1024; // files above 1 MB stream instead of decoding up front

// miniaudio's file access: files in a mounted pack (core/Files.h) are read whole, others by miniaudio as before.
struct PackVfs {
    ma_vfs_callbacks callbacks{}; // first: miniaudio sees only this
    ma_default_vfs disk{};
    struct File {
        ma_vfs_file disk = nullptr; // else packed
        std::vector<u8> bytes;
        usize at = 0;
    };

    PackVfs() {
        ma_default_vfs_init(&disk, nullptr);
        callbacks.onOpen = [](ma_vfs* vfs, const char* path, ma_uint32 mode, ma_vfs_file* out) {
            auto f = std::make_unique<File>();
            if (inPack(path)) {
                std::optional<std::vector<u8>> bytes = readFile(path);
                if (!bytes || (mode & MA_OPEN_MODE_WRITE)) return MA_DOES_NOT_EXIST;
                f->bytes = std::move(*bytes);
            } else if (const ma_result r = ma_vfs_open(diskOf(vfs), path, mode, &f->disk); r != MA_SUCCESS) {
                return r;
            }
            *out = f.release();
            return MA_SUCCESS;
        };
        callbacks.onClose = [](ma_vfs* vfs, ma_vfs_file file) {
            const std::unique_ptr<File> f(static_cast<File*>(file));
            return f->disk ? ma_vfs_close(diskOf(vfs), f->disk) : MA_SUCCESS;
        };
        callbacks.onRead = [](ma_vfs* vfs, ma_vfs_file file, void* to, size_t size, size_t* read) {
            File& f = *static_cast<File*>(file);
            if (f.disk) return ma_vfs_read(diskOf(vfs), f.disk, to, size, read);
            const usize n = std::min(size, f.bytes.size() - f.at);
            std::memcpy(to, f.bytes.data() + f.at, n);
            f.at += n;
            if (read) *read = n;
            return n == 0 && size > 0 ? MA_AT_END : MA_SUCCESS;
        };
        callbacks.onSeek = [](ma_vfs* vfs, ma_vfs_file file, ma_int64 offset, ma_seek_origin origin) {
            File& f = *static_cast<File*>(file);
            if (f.disk) return ma_vfs_seek(diskOf(vfs), f.disk, offset, origin);
            const auto size = static_cast<ma_int64>(f.bytes.size());
            const ma_int64 to = offset + (origin == ma_seek_origin_start     ? 0
                                          : origin == ma_seek_origin_current ? static_cast<ma_int64>(f.at)
                                                                             : size);
            if (to < 0 || to > size) return MA_BAD_SEEK;
            f.at = static_cast<usize>(to);
            return MA_SUCCESS;
        };
        callbacks.onTell = [](ma_vfs* vfs, ma_vfs_file file, ma_int64* at) {
            const File& f = *static_cast<File*>(file);
            if (f.disk) return ma_vfs_tell(diskOf(vfs), f.disk, at);
            *at = static_cast<ma_int64>(f.at);
            return MA_SUCCESS;
        };
        callbacks.onInfo = [](ma_vfs* vfs, ma_vfs_file file, ma_file_info* info) {
            const File& f = *static_cast<File*>(file);
            if (f.disk) return ma_vfs_info(diskOf(vfs), f.disk, info);
            info->sizeInBytes = f.bytes.size();
            return MA_SUCCESS;
        };
    }
    static ma_vfs* diskOf(ma_vfs* vfs) { return &static_cast<PackVfs*>(vfs)->disk; }
};
}

struct AudioEngine::Impl {
    PackVfs vfs; // before the engine, which uses it until it's gone
    ma_engine engine{};
    bool initialized = false;
    bool noDevice = false;
    bool paused = false;
    u32 channels = 2;
    std::filesystem::path root;
    std::function<std::filesystem::path(std::string_view)> finder;
    std::unique_ptr<EchoNode> echo;
    struct Sound {
        ma_sound sound{};
        VoiceNode space; // between the sound and the mix
        ~Sound() {
            if (loaded) ma_sound_uninit(&sound);
            if (placed) ma_node_uninit(&space.base, nullptr);
        }
        bool loaded = false, placed = false; // a damaged file has neither
        std::string path;
        u64 order = 0; // start order, to drop the oldest one-shot when out of voices
        float volume = 1.0f; // its own gain, before its group's
        Group group = Group::Effects;
    };
    float groups[static_cast<usize>(Group::Count)] = {1.0f, 1.0f, 1.0f};
    float master = 1.0f;
    void applyVolume(Sound& s) {
        // After its node, which may hold some frames already: a new volume is heard at once.
        for (const ma_uint32 bus : {0u, 1u}) ma_node_set_output_bus_volume(&s.space.base, bus, s.volume * groups[static_cast<usize>(s.group)]);
    }
    std::unordered_map<u32, std::unique_ptr<Sound>> voices;
    std::unordered_set<std::string> failed; // paths that failed to load (logged once)
    u32 nextId = 1;
    u64 started = 0;

    std::filesystem::path resolve(std::string_view path) const {
        const std::filesystem::path p(path);
        if (finder && !p.is_absolute()) return finder(path);
        return p.is_absolute() || root.empty() ? p : root / p;
    }

    void release(u32 id) {
        const auto it = voices.find(id);
        if (it == voices.end()) return;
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
    config.pResourceManagerVFS = &m->vfs;
    const ma_result r = ma_engine_init(&config, &m->engine);
    if (r != MA_SUCCESS) {
        log::warn("Audio disabled: no output device ({})", ma_result_description(r));
        return false;
    }
    m->initialized = true;
    m->noDevice = options.noDevice;
    m->channels = ma_engine_get_channels(&m->engine);
    m->paused = false;
    auto echo = std::make_unique<EchoNode>();
    if (echo->init(ma_engine_get_node_graph(&m->engine), m->channels, ma_engine_get_sample_rate(&m->engine))) {
        ma_node_attach_output_bus(&echo->base, 0, ma_engine_get_endpoint(&m->engine), 0);
        m->echo = std::move(echo);
    }
    return true;
}

void AudioEngine::shutdown() {
    if (!m || !m->initialized) return;
    m->voices.clear();
    if (m->echo) ma_node_uninit(&m->echo->base, nullptr);
    m->echo.reset();
    ma_engine_uninit(&m->engine);
    m->initialized = false;
}

bool AudioEngine::initialized() const { return m->initialized; }

void AudioEngine::setAssetRoot(std::filesystem::path root) {
    m->root = std::move(root);
    m->failed.clear();
}

void AudioEngine::setAssetFinder(std::function<std::filesystem::path(std::string_view)> finder) {
    m->finder = std::move(finder);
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
    const std::optional<u64> size = fileSize(file);
    if (!size) {
        log::error("Audio: can't open '{}'", key);
        m->failed.insert(key);
        return {};
    }
    auto s = std::make_unique<Impl::Sound>();
    const ma_uint32 flags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_DEFAULT_ATTACHMENT |
                            (*size > kStreamThreshold ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE);
    const ma_result r = ma_sound_init_from_file(&m->engine, file.string().c_str(), flags, nullptr, nullptr, &s->sound);
    if (r != MA_SUCCESS) {
        log::error("Audio: can't decode '{}' ({})", key, ma_result_description(r));
        m->failed.insert(key);
        return {};
    }
    s->loaded = true;
    if (!s->space.init(ma_engine_get_node_graph(&m->engine), m->channels, ma_engine_get_sample_rate(&m->engine), std::clamp(params.muffle, 0.0f, 1.0f),
                       std::clamp(params.echo, 0.0f, 4.0f))) {
        log::error("Audio: can't play '{}'", key);
        return {};
    }
    s->placed = true;
    ma_node_attach_output_bus(&s->space.base, 0, ma_engine_get_endpoint(&m->engine), 0);
    if (m->echo) ma_node_attach_output_bus(&s->space.base, 1, &m->echo->base, 0);
    ma_node_attach_output_bus(&s->sound, 0, &s->space.base, 0);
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
    m->voices.clear();
    if (m->echo) m->echo->clear = true; // and what still echoes of them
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

void AudioEngine::setPan(Voice voice, float pan) {
    if (const auto it = m->voices.find(voice.id); it != m->voices.end())
        ma_sound_set_pan(&it->second->sound, std::clamp(pan, -1.0f, 1.0f));
}

void AudioEngine::setMuffle(Voice voice, float muffle) {
    if (const auto it = m->voices.find(voice.id); it != m->voices.end()) it->second->space.muffle = std::clamp(muffle, 0.0f, 1.0f);
}

void AudioEngine::setEcho(Voice voice, float amount) {
    if (const auto it = m->voices.find(voice.id); it != m->voices.end()) it->second->space.echo = std::clamp(amount, 0.0f, 4.0f);
}

void AudioEngine::setEcho(const Echo& echo) {
    if (!m->echo) return;
    m->echo->level = std::clamp(echo.level, 0.0f, 1.0f);
    m->echo->seconds = std::clamp(echo.seconds, 0.05f, 20.0f);
    m->echo->brightness = std::clamp(echo.brightness, 0.0f, 1.0f);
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
    AYANA_PROFILE_SCOPE_IN(Game, "Audio");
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

std::optional<AudioDescription> describeAudio(const std::filesystem::path& file, usize buckets) {
    const std::optional<std::vector<u8>> bytes = readFile(file);
    if (!bytes || bytes->empty()) return std::nullopt;
    ma_decoder decoder;
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0); // the file's own channels and rate
    if (ma_decoder_init_memory(bytes->data(), bytes->size(), &config, &decoder) != MA_SUCCESS) return std::nullopt;
    AudioDescription out{.channels = decoder.outputChannels, .sampleRate = decoder.outputSampleRate};
    // The length isn't in every file, so peaks are kept for each few frames first, and shared out at the end.
    constexpr ma_uint64 kStep = 256;
    std::vector<float> fine, chunk(kStep * out.channels);
    u64 frames = 0;
    for (ma_uint64 read = 0; ma_decoder_read_pcm_frames(&decoder, chunk.data(), kStep, &read), read > 0; frames += read) {
        float peak = 0.0f;
        for (usize i = 0; i < read * out.channels; ++i) peak = std::max(peak, std::abs(chunk[i]));
        fine.push_back(std::min(peak, 1.0f));
    }
    ma_decoder_uninit(&decoder);
    if (frames == 0 || out.sampleRate == 0) return std::nullopt;
    out.seconds = static_cast<float>(static_cast<double>(frames) / out.sampleRate);
    out.peaks.resize(buckets);
    for (usize i = 0; i < buckets; ++i) {
        const usize from = i * fine.size() / buckets, to = std::max(from + 1, (i + 1) * fine.size() / buckets);
        out.peaks[i] = *std::max_element(fine.begin() + static_cast<std::ptrdiff_t>(from), fine.begin() + static_cast<std::ptrdiff_t>(std::min(to, fine.size())));
    }
    return out;
}

} // namespace ayana::audio
