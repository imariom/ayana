#include "ayana/scene/Timeline.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>

namespace ayana::scene {

using math::vec3;
using math::vec4;
using Track = Timeline::Track;
using Item = Timeline::Item;
using Ease = Timeline::Ease;

namespace {
constexpr std::array kKinds{"camera", "field", "active", "clip", "sound", "event"};
constexpr std::array kItems{"shot", "key", "active", "clip", "sound", "event"};
constexpr std::array kEases{"step", "linear", "smooth", "in", "out", "curve"};
constexpr std::array kGroups{std::pair{"effects", SoundGroup::Effects}, std::pair{"music", SoundGroup::Music}, std::pair{"voice", SoundGroup::Voice}};

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

// The next word, taken off the front.
std::string_view word(std::string_view& s) {
    s = trim(s);
    const usize end = std::min(s.find_first_of(" \t"), s.size());
    const std::string_view w = s.substr(0, end);
    s = trim(s.substr(end));
    return w;
}

bool number(std::string_view s, float& out) { // strtof: Apple's float from_chars needs macOS 26
    const std::string text(s);
    char* end = nullptr;
    const float v = std::strtof(text.c_str(), &end);
    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

template <class A> i32 indexOf(const A& names, std::string_view name) {
    for (usize i = 0; i < names.size(); ++i)
        if (name == names[i]) return static_cast<i32>(i);
    return -1;
}

float& part(vec4& v, i32 i) { return (&v.x)[i]; }
float part(const vec4& v, i32 i) { return (&v.x)[i]; }
} // namespace

const char* timelineKindName(Track::Kind kind) { return kKinds[static_cast<usize>(kind)]; }
const char* timelineEaseName(Ease ease) { return kEases[static_cast<usize>(ease)]; }

float Timeline::seconds() const {
    if (length > 0.0f) return length;
    float last = 0.0f;
    for (const Track& t : tracks)
        if (!t.items.empty()) last = std::max(last, t.items.back().at);
    return last;
}

void sortTimeline(Track& track) { std::ranges::stable_sort(track.items, {}, &Item::at); }

Timeline parseTimeline(std::string_view text, std::vector<std::string>& errors) {
    Timeline t;
    int line = 0;
    bool skipping = false; // the track before the item couldn't be read, which was said
    const auto bad = [&](std::string what) { errors.push_back(std::format("line {}: {}", line, what)); };
    for (usize at = 0; at < text.size();) {
        const usize end = std::min(text.find('\n', at), text.size());
        const std::string_view all = trim(text.substr(at, end - at));
        at = end + 1;
        ++line;
        if (all.empty() || all[0] == '#') continue;
        const usize eq = all.find('=');
        const std::string_view key = trim(all.substr(0, eq));
        std::string_view rest = eq == std::string_view::npos ? std::string_view() : trim(all.substr(eq + 1));
        if (key == "length") {
            if (!number(rest, t.length) || t.length < 0.0f) {
                t.length = 0.0f;
                bad("length is a number of seconds");
            }
            continue;
        }
        if (key == "track") {
            const std::string_view kind = word(rest);
            const i32 k = indexOf(kKinds, kind);
            skipping = k < 0;
            if (skipping) {
                bad(std::format("no track is called '{}' (camera, field, active, clip, sound, event)", kind));
                continue;
            }
            Track track;
            track.kind = static_cast<Track::Kind>(k);
            if (track.kind == Track::Kind::Field) {
                const usize colon = rest.rfind(':');
                track.object = trim(rest.substr(0, colon));
                if (colon != std::string_view::npos) track.field = trim(rest.substr(colon + 1));
                if (track.field.empty()) bad("a field track is an object, ':' and a field (Door : rotation)");
            } else if (track.kind == Track::Kind::Sound) {
                const auto g = std::ranges::find_if(kGroups, [&](const auto& x) { return rest == x.first; });
                if (g != kGroups.end()) track.group = g->second;
                else if (!rest.empty()) bad(std::format("no volume group is called '{}' (effects, music, voice)", rest));
            } else if (track.kind != Track::Kind::Camera && track.kind != Track::Kind::Event) {
                track.object = rest;
            }
            t.tracks.push_back(std::move(track));
            continue;
        }
        const i32 k = indexOf(kItems, key);
        if (k < 0) {
            bad(std::format("'{}' isn't part of a timeline", key));
            continue;
        }
        if (skipping) continue;
        if (t.tracks.empty() || t.tracks.back().kind != static_cast<Track::Kind>(k)) {
            bad(std::format("'{}' belongs in a {} track", key, kKinds[static_cast<usize>(k)]));
            continue;
        }
        Track& track = t.tracks.back();
        Item item;
        if (!number(word(rest), item.at) || item.at < 0.0f) {
            bad(std::format("{}: it starts with a time in seconds", key));
            continue;
        }
        bool ok = true;
        switch (track.kind) {
        case Track::Kind::Camera: ok = number(word(rest), item.amount) && item.amount >= 0.0f; break;
        case Track::Kind::Field: {
            const i32 ease = indexOf(kEases, word(rest));
            ok = ease >= 0;
            if (ok) item.ease = static_cast<Ease>(ease);
            i32 n = 0;
            for (; ok && !rest.empty(); ++n) ok = n < 4 && number(word(rest), part(item.value, n));
            ok = ok && n > 0 && (track.items.empty() || n == track.width);
            if (ok) track.width = n;
            break;
        }
        case Track::Kind::Active:
            ok = rest == "on" || rest == "off";
            item.value.x = rest == "on" ? 1.0f : 0.0f;
            break;
        case Track::Kind::Clip: {
            ok = number(word(rest), item.amount) && item.amount >= 0.0f;
            const std::string_view mode = word(rest);
            ok = ok && (mode == "loop" || mode == "once");
            item.loop = mode == "loop";
            break;
        }
        case Track::Kind::Sound: ok = number(word(rest), item.amount) && item.amount >= 0.0f && !rest.empty(); break;
        case Track::Kind::Event: ok = !rest.empty(); break;
        }
        if (!ok) {
            constexpr std::array kForms{"shot = seconds blend Camera", "key = seconds ease values (as many as the keys before it)", "active = seconds on",
                                        "clip = seconds fade loop Animation", "sound = seconds volume File", "event = seconds name"};
            bad(std::format("it should be: {}", kForms[static_cast<usize>(k)]));
            continue;
        }
        if (track.kind != Track::Kind::Field && track.kind != Track::Kind::Active) item.name = rest;
        track.items.push_back(std::move(item));
    }
    for (Track& track : t.tracks) sortTimeline(track);
    return t;
}

std::string writeTimeline(const Timeline& t) {
    std::string out = std::format("length = {}\n", t.length);
    for (const Track& track : t.tracks) {
        out += std::format("\ntrack = {}", timelineKindName(track.kind));
        if (track.kind == Track::Kind::Field) out += std::format(" {} : {}", track.object, track.field);
        else if (track.kind == Track::Kind::Sound) out += std::string(" ") + std::ranges::find(kGroups, track.group, &std::pair<const char*, SoundGroup>::second)->first;
        else if (!track.object.empty()) out += " " + track.object;
        out += '\n';
        for (const Item& i : track.items) {
            std::string rest;
            switch (track.kind) {
            case Track::Kind::Camera: rest = std::format("{} {}", i.amount, i.name); break;
            case Track::Kind::Field:
                rest = timelineEaseName(i.ease);
                for (i32 k = 0; k < track.width; ++k) rest += std::format(" {}", part(i.value, k));
                break;
            case Track::Kind::Active: rest = i.value.x != 0.0f ? "on" : "off"; break;
            case Track::Kind::Clip: rest = std::format("{} {} {}", i.amount, i.loop ? "loop" : "once", i.name); break;
            case Track::Kind::Sound: rest = std::format("{} {}", i.amount, i.name); break;
            case Track::Kind::Event: rest = i.name; break;
            }
            while (!rest.empty() && rest.back() == ' ') rest.pop_back();
            out += std::format("{} = {} {}\n", kItems[static_cast<usize>(track.kind)], i.at, rest);
        }
    }
    return out;
}

i32 timelineItem(const Track& track, float seconds) {
    const auto after = std::ranges::upper_bound(track.items, seconds, {}, &Item::at);
    return static_cast<i32>(after - track.items.begin()) - 1;
}

vec4 timelineValue(const Track& track, float seconds) {
    const std::vector<Item>& k = track.items;
    if (k.empty()) return {};
    const i32 now = timelineItem(track, seconds);
    if (now < 0) return k.front().value;
    const usize i = static_cast<usize>(now);
    if (i + 1 >= k.size() || k[i].ease == Ease::Step) return k[i].value;
    const Item &a = k[i], &b = k[i + 1];
    const float span = b.at - a.at;
    float t = span > 0.0f ? (seconds - a.at) / span : 1.0f;
    if (a.ease == Ease::Curve) {
        // The way it goes through a key is the way from the one before to the one after; it starts and ends at rest.
        const auto slope = [&](usize n) {
            if (n == 0 || n + 1 >= k.size() || !(k[n + 1].at > k[n - 1].at)) return vec4{};
            return (k[n + 1].value - k[n - 1].value) * (span / (k[n + 1].at - k[n - 1].at));
        };
        const float t2 = t * t, t3 = t2 * t;
        return a.value * (2 * t3 - 3 * t2 + 1) + slope(i) * (t3 - 2 * t2 + t) + b.value * (3 * t2 - 2 * t3) + slope(i + 1) * (t3 - t2);
    }
    if (a.ease == Ease::Smooth) t = t * t * (3.0f - 2.0f * t);
    else if (a.ease == Ease::In) t = t * t;
    else if (a.ease == Ease::Out) t = t * (2.0f - t);
    return a.value + (b.value - a.value) * t;
}

namespace {
bool goesBy(const Scene& scene, EntityId e, std::string_view name) {
    for (;;) {
        if (!scene.exists(e)) return false;
        if (scene.name(e) == name) return true;
        const usize slash = name.rfind('/');
        if (slash == std::string_view::npos || scene.name(e) != name.substr(slash + 1)) return false;
        name = name.substr(0, slash);
        e = scene.parent(e);
    }
}
} // namespace

EntityId timelineObject(const Scene& scene, EntityId owner, std::string_view name) {
    if (name.empty()) return kNoEntity;
    if (name == ".") return owner;
    EntityId found = kNoEntity;
    for (const EntityId e : scene.all()) {
        if (!goesBy(scene, e, name)) continue;
        for (EntityId up = scene.parent(e); scene.exists(up); up = scene.parent(up))
            if (up == owner) return e;
        if (found == kNoEntity) found = e;
    }
    return found;
}

std::optional<TimelineField> timelineField(const Scene& scene, EntityId e, std::string_view path, std::string& error) {
    TimelineField f;
    if (path == "position" || path == "rotation" || path == "scale") {
        f.own = path == "position" ? TimelineField::Own::Position : path == "rotation" ? TimelineField::Own::Rotation : TimelineField::Own::Scale;
        f.width = 3;
        return f;
    }
    const usize dot = path.find('.');
    f.type = dot == std::string_view::npos ? nullptr : reflect::registry().find(path.substr(0, dot));
    if (!f.type || !f.type->component || f.type->attributes.flag("Transient")) {
        error = std::format("no field is called '{}' (position, rotation, scale, or Component.field)", path);
        return std::nullopt;
    }
    if (!f.type->component->has(scene.world(), e)) {
        error = std::format("it has no {}", f.type->name);
        return std::nullopt;
    }
    f.field = f.type->field(path.substr(dot + 1));
    if (!f.field) {
        error = std::format("{} has no field '{}'", f.type->name, path.substr(dot + 1));
        return std::nullopt;
    }
    switch (f.field->type->kind) {
    case reflect::Kind::Float: break;
    case reflect::Kind::Int: break;
    case reflect::Kind::Bool:
    case reflect::Kind::Enum: f.steps = true; break;
    case reflect::Kind::Vec2: f.width = 2; break;
    case reflect::Kind::Vec3: f.width = 3; break;
    case reflect::Kind::Vec4: f.width = 4; break;
    default: error = std::format("'{}' isn't a number, a switch, a choice or a color", path); return std::nullopt;
    }
    return f;
}

vec4 readTimelineField(Scene& scene, EntityId e, const TimelineField& f) {
    vec4 out{};
    if (f.own != TimelineField::Own::None) {
        const Transform& t = scene.transform(e);
        const vec3 v = f.own == TimelineField::Own::Position ? t.position : f.own == TimelineField::Own::Scale ? t.scale : math::toEuler(t.rotation) * (180.0f / math::kPi);
        return {v.x, v.y, v.z, 0.0f};
    }
    const void* p = f.field->get(f.type->component->get(scene.world(), e));
    switch (f.field->type->kind) {
    case reflect::Kind::Float: out.x = static_cast<float>(reflect::readFloat(*f.field->type, p)); break;
    case reflect::Kind::Int:
    case reflect::Kind::Bool:
    case reflect::Kind::Enum: out.x = static_cast<float>(reflect::readInt(*f.field->type, p)); break;
    default:
        for (i32 i = 0; i < f.width; ++i) part(out, i) = static_cast<const float*>(p)[i];
    }
    return out;
}

void writeTimelineField(Scene& scene, EntityId e, const TimelineField& f, vec4 value) {
    if (f.own != TimelineField::Own::None) {
        Transform& t = scene.transform(e);
        if (f.own == TimelineField::Own::Position) t.position = value.xyz();
        else if (f.own == TimelineField::Own::Scale) t.scale = value.xyz();
        else t.rotation = math::quat::fromEuler(value.xyz() * (math::kPi / 180.0f));
        return;
    }
    void* p = f.field->get(f.type->component->get(scene.world(), e));
    switch (f.field->type->kind) {
    case reflect::Kind::Float: reflect::writeFloat(*f.field->type, p, static_cast<double>(value.x)); break;
    case reflect::Kind::Int:
    case reflect::Kind::Bool:
    case reflect::Kind::Enum: reflect::writeInt(*f.field->type, p, std::lround(value.x)); break;
    default:
        for (i32 i = 0; i < f.width; ++i) static_cast<float*>(p)[i] = part(value, i);
    }
}

std::vector<std::string> timelineFields(const Scene& scene, EntityId e) {
    std::vector<std::string> out{"position", "rotation", "scale"};
    std::string ignored;
    for (const reflect::TypeInfo* t : reflect::registry().components()) {
        if (t->attributes.flag("Hidden") || t->attributes.flag("Transient") || t->attributes.flag("NoScript") || !t->component->has(scene.world(), e)) continue;
        for (const reflect::FieldInfo& f : t->fields) {
            if (f.attributes.flag("Hidden") || f.attributes.flag("Transient")) continue;
            const std::string path = std::format("{}.{}", t->name, f.name);
            if (timelineField(scene, e, path, ignored)) out.push_back(path);
        }
    }
    return out;
}

const Timeline* TimelineSystem::timeline(const std::string& path) {
    if (path.empty()) return nullptr;
    const auto it = m_timelines.find(path);
    if (it != m_timelines.end()) return it->second.get();
    std::unique_ptr<Timeline> made;
    if (const std::optional<std::string> text = m_loader ? m_loader(path) : std::nullopt) {
        std::vector<std::string> errors;
        made = std::make_unique<Timeline>(parseTimeline(*text, errors));
        for (const std::string& e : errors) log::warn("{}: {}", path, e);
    } else {
        log::warn("Timeline: {} can't be read", path);
    }
    return (m_timelines[path] = std::move(made)).get();
}

void TimelineSystem::invalidate(std::string_view path) {
    if (path.empty()) m_timelines.clear();
    else m_timelines.erase(std::string(path));
    m_warned.clear();
}

void TimelineSystem::warnOnce(const std::string& what) {
    if (!m_quiet && m_warned.emplace(what, true).second) log::warn("Timeline: {}", what);
}

EntityId TimelineSystem::object(const Scene& scene, EntityId owner, const std::string& name) {
    if (name.empty() || name == ".") return name.empty() ? kNoEntity : owner;
    Found& f = m_found[owner.bits()][name];
    if (goesBy(scene, f.entity, name)) return f.entity;
    if (f.wait > 0) { // it wasn't there: looked for again now and then, as it may be made later
        --f.wait;
        return kNoEntity;
    }
    f.entity = timelineObject(scene, owner, name);
    f.wait = f.entity == kNoEntity ? 30 : 0;
    return f.entity;
}

void TimelineSystem::show(Scene& scene, EntityId owner, const Timeline& t, float seconds, const std::function<void(EntityId)>& moved) {
    for (const Track& track : t.tracks) {
        if (track.items.empty() || track.kind == Track::Kind::Sound || track.kind == Track::Kind::Event) continue;
        const i32 now = timelineItem(track, seconds);
        const Item* item = now >= 0 ? &track.items[static_cast<usize>(now)] : nullptr;
        const Item* before = now >= 1 ? &track.items[static_cast<usize>(now) - 1] : nullptr;
        const auto fade = [&] { return item->amount > 0.0f ? std::clamp((seconds - item->at) / item->amount, 0.0f, 1.0f) : 1.0f; };
        if (track.kind == Track::Kind::Camera) {
            const auto camera = [&](const Item* i) {
                if (!i || i->name.empty()) return kNoEntity;
                const EntityId e = object(scene, owner, i->name);
                if (!scene.exists(e) || !scene.has<CameraComponent>(e)) {
                    warnOnce(std::format("there's no camera called '{}'", i->name));
                    return kNoEntity;
                }
                return e;
            };
            if (!item) continue;
            const float p = fade();
            scene.cameraEffects().shot = {.from = p < 1.0f ? camera(before) : kNoEntity, .to = camera(item), .part = p * p * (3.0f - 2.0f * p), .on = true};
            m_camera = owner;
            continue;
        }
        const EntityId e = object(scene, owner, track.object);
        if (!scene.exists(e)) {
            warnOnce(std::format("there's no object called '{}'", track.object));
            continue;
        }
        if (track.kind == Track::Kind::Active) {
            if (item) scene.info(e).active = item->value.x != 0.0f;
        } else if (track.kind == Track::Kind::Field) {
            std::string error;
            const auto field = timelineField(scene, e, track.field, error);
            if (field && field->width != track.width) error = std::format("'{}' has {} numbers, and its keys {}", track.field, field->width, track.width);
            if (!error.empty()) {
                warnOnce(std::format("{}: {}", track.object, error));
                continue;
            }
            writeTimelineField(scene, e, *field, field->steps ? track.items[static_cast<usize>(std::max(now, 0))].value : timelineValue(track, seconds));
            if (field->own != TimelineField::Own::None && moved) moved(e);
        } else if (item) { // Clip
            if (Animator3D* a = scene.get<Animator3D>(e)) {
                a->shown.clear();
                const float p = fade();
                if (p < 1.0f && before && !before->name.empty()) a->shown.push_back({before->name, seconds - before->at, 1.0f, before->loop});
                a->shown.push_back({item->name, seconds - item->at, p * p * (3.0f - 2.0f * p), item->loop});
            } else if (Animator2D* a2 = scene.get<Animator2D>(e)) {
                a2->shown = item->name;
                a2->shownTime = seconds - item->at;
            } else {
                warnOnce(std::format("'{}' has no Animator 3D or 2D to play '{}'", track.object, item->name));
            }
        }
    }
}

// What a timeline comes by from `from` to `to`; the first time, also what's right at its start.
void TimelineSystem::passed(const Timeline& t, EntityId e, float from, float to, bool first, bool sounds, std::vector<Event>& out) const {
    std::vector<std::pair<float, Event>> due;
    for (const Track& track : t.tracks) {
        if (track.kind != Track::Kind::Event && (track.kind != Track::Kind::Sound || !sounds)) continue;
        for (const Item& i : track.items)
            if ((i.at > from || (first && i.at >= from)) && i.at <= to)
                due.emplace_back(i.at, track.kind == Track::Kind::Event ? Event{.entity = e, .name = i.name}
                                                                       : Event{.entity = e, .kind = Event::Kind::Sound, .name = i.name, .volume = i.amount, .group = track.group});
    }
    std::ranges::stable_sort(due, {}, &std::pair<float, Event>::first);
    for (auto& [at, event] : due) out.push_back(std::move(event));
}

void TimelineSystem::release(Scene& scene, EntityId e) {
    if (m_camera != e) return;
    scene.cameraEffects().shot = {};
    m_camera = kNoEntity;
}

void TimelineSystem::play(TimelinePlayer& p, float from) {
    m_found.clear(); // looked for afresh
    p.playing = p.begun = true;
    p.fresh = true;
    p.time = std::max(from, 0.0f);
}

void TimelineSystem::stop(Scene& scene, EntityId e) {
    if (TimelinePlayer* p = scene.get<TimelinePlayer>(e)) p->playing = false;
    release(scene, e);
}

std::vector<TimelineSystem::Event> TimelineSystem::finish(Scene& scene, EntityId e, const std::function<void(EntityId)>& moved) {
    std::vector<Event> out;
    TimelinePlayer* p = scene.get<TimelinePlayer>(e);
    const Timeline* t = p && p->playing ? timeline(p->timeline) : nullptr;
    if (!t) return out;
    const float end = t->seconds();
    passed(*t, e, p->time, end, p->fresh, false, out);
    p->time = end;
    p->playing = p->fresh = false;
    show(scene, e, *t, end, moved);
    out.push_back({.entity = e, .kind = Event::Kind::Finished});
    release(scene, e);
    return out;
}

std::vector<TimelineSystem::Event> TimelineSystem::update(Scene& scene, float dt, const std::function<void(EntityId)>& moved) {
    std::vector<Event> out;
    if (m_camera != kNoEntity && !(scene.exists(m_camera) && scene.has<TimelinePlayer>(m_camera))) release(scene, m_camera); // it's gone
    if (scene.world().count<TimelinePlayer>() == 0) return out;
    AYANA_PROFILE_SCOPE_IN(Game, "Timelines");
    std::vector<EntityId> players;
    scene.world().view<TimelinePlayer>().each([&](EntityId e, TimelinePlayer&) { players.push_back(e); });
    std::ranges::sort(players, {}, [](EntityId e) { return e.bits(); }); // a fixed order
    for (const EntityId e : players) {
        TimelinePlayer* p = scene.get<TimelinePlayer>(e);
        if (!p->enabled || !scene.isActiveInHierarchy(e)) {
            release(scene, e);
            continue;
        }
        if (p->playOnStart && !p->begun) play(*p);
        if (!p->playing) continue;
        const Timeline* t = timeline(p->timeline);
        if (!t) {
            p->playing = false;
            continue;
        }
        const float end = t->seconds(), before = p->time;
        const bool first = std::exchange(p->fresh, false);
        // The first frame shows where it begins, so that nothing of it is missed.
        p->time += first ? 0.0f : std::max(dt, 0.0f) * std::max(p->speed, 0.0f);
        bool ended = p->time >= end;
        passed(*t, e, before, std::min(p->time, end), first, true, out);
        if (ended && p->loop && end > 0.0f) {
            p->time = std::fmod(p->time, end);
            passed(*t, e, 0.0f, p->time, true, true, out);
            ended = false;
        }
        p->time = std::min(p->time, end);
        show(scene, e, *t, p->time, moved);
        if (ended) {
            p->playing = false;
            out.push_back({.entity = e, .kind = Event::Kind::Finished});
            release(scene, e);
        }
    }
    return out;
}

} // namespace ayana::scene
