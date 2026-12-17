#include "ayana/scene/Animation3D.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <format>

namespace ayana::scene {

using math::mat4;
using math::quat;
using math::vec3;
using math::vec4;

// --- Rigs ---

Rig Rig::of(assets::ModelData&& model) { return {std::move(model.nodes), std::move(model.joints), std::move(model.clips)}; }

const assets::ModelClip* Rig::clip(std::string_view name) const {
    if (name.empty()) return clips.empty() ? nullptr : &clips.front();
    const auto it = std::ranges::find(clips, name, &assets::ModelClip::name);
    return it != clips.end() ? &*it : nullptr;
}

i32 Rig::node(std::string_view name) const {
    const auto it = std::ranges::find(nodes, name, &assets::ModelNode::name);
    return it != nodes.end() ? static_cast<i32>(it - nodes.begin()) : -1;
}

std::vector<float> Rig::from(std::string_view joint) const {
    std::vector<float> out(nodes.size(), 0.0f);
    const i32 top = node(joint);
    if (top < 0) return out;
    for (usize i = static_cast<usize>(top); i < nodes.size(); ++i)
        if (static_cast<i32>(i) == top || (nodes[i].parent >= 0 && out[static_cast<usize>(nodes[i].parent)] > 0.0f)) out[i] = 1.0f;
    return out;
}

// --- Poses ---

Pose restPose(const Rig& rig) {
    Pose p;
    for (const assets::ModelNode& n : rig.nodes) p.places.push_back({n.position, n.rotation, n.scale});
    return p;
}

float clipTime(const assets::ModelClip& clip, float seconds, bool loop) {
    if (clip.seconds <= 0.0f || !std::isfinite(seconds)) return 0.0f;
    if (!loop) return std::clamp(seconds, 0.0f, clip.seconds);
    const float t = std::fmod(seconds, clip.seconds);
    return t < 0.0f ? t + clip.seconds : t;
}

void sampleClip(const assets::ModelClip& clip, float seconds, Pose& pose) {
    using Path = assets::ModelClip::Path;
    using Between = assets::ModelClip::Between;
    for (const assets::ModelClip::Channel& c : clip.channels) {
        if (c.node >= pose.places.size() || c.times.empty()) continue;
        const usize each = c.between == Between::Cubic ? 3 : 1, value = each / 2; // the value's place among a key's
        const auto next = static_cast<usize>(std::upper_bound(c.times.begin(), c.times.end(), seconds) - c.times.begin());
        const usize a = next > 0 ? next - 1 : 0, b = std::min(next, c.times.size() - 1);
        const vec4 from = c.values[a * each + value], to = c.values[b * each + value];
        const float gap = c.times[b] - c.times[a], t = gap > 0.0f ? std::clamp((seconds - c.times[a]) / gap, 0.0f, 1.0f) : 0.0f;
        Pose::Place& place = pose.places[c.node];
        if (c.path == Path::Rotation) {
            const quat q{from.x, from.y, from.z, from.w}, r{to.x, to.y, to.z, to.w};
            if (c.between == Between::Linear) {
                place.rotation = math::slerp(math::normalize(q), math::normalize(r), t);
                continue;
            }
        }
        vec4 v = from;
        if (c.between == Between::Linear) v = from + (to - from) * t;
        if (c.between == Between::Cubic && gap > 0.0f) {
            const float t2 = t * t, t3 = t2 * t;
            v = from * (2 * t3 - 3 * t2 + 1) + c.values[a * 3 + 2] * (gap * (t3 - 2 * t2 + t)) + to * (3 * t2 - 2 * t3) + c.values[b * 3] * (gap * (t3 - t2));
        }
        if (c.path == Path::Rotation) place.rotation = math::normalize(quat{v.x, v.y, v.z, v.w});
        else (c.path == Path::Position ? place.position : place.scale) = v.xyz();
    }
}

void blendPose(Pose& pose, const Pose& to, float part, std::span<const float> weights) {
    for (usize i = 0; i < std::min(pose.places.size(), to.places.size()); ++i) {
        const float w = part * (i < weights.size() ? weights[i] : weights.empty() ? 1.0f : 0.0f);
        if (w <= 0.0f) continue;
        Pose::Place& a = pose.places[i];
        const Pose::Place& b = to.places[i];
        if (w >= 1.0f) {
            a = b;
            continue;
        }
        a.position += (b.position - a.position) * w;
        a.scale += (b.scale - a.scale) * w;
        a.rotation = math::slerp(a.rotation, b.rotation, w);
    }
}

std::vector<mat4> nodePlaces(const Rig& rig, const Pose& pose) {
    std::vector<mat4> out(rig.nodes.size());
    for (usize i = 0; i < out.size(); ++i) {
        const mat4 local = pose.places[i].local();
        out[i] = rig.nodes[i].parent >= 0 ? out[static_cast<usize>(rig.nodes[i].parent)] * local : local;
    }
    return out;
}

Skinning skinning(const Rig& rig, std::span<const mat4> places) {
    Skinning s;
    s.joints.reserve(rig.joints.size());
    s.boxMin = {FLT_MAX, FLT_MAX, FLT_MAX};
    s.boxMax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const assets::ModelJoint& j : rig.joints) {
        const mat4& at = places[j.node];
        s.joints.push_back(at * j.toJoint);
        if (j.boxMin.x > j.boxMax.x) continue; // nothing follows it
        // A vertex between joints is between the places they'd each give it, so inside the boxes' own box.
        const vec3 middle = math::transformPoint(at, (j.boxMin + j.boxMax) * 0.5f), half = (j.boxMax - j.boxMin) * 0.5f;
        vec3 reach;
        for (int k = 0; k < 3; ++k) reach[k] = std::abs(at.cols[0][k]) * half.x + std::abs(at.cols[1][k]) * half.y + std::abs(at.cols[2][k]) * half.z;
        s.boxMin = math::min(s.boxMin, middle - reach);
        s.boxMax = math::max(s.boxMax, middle + reach);
    }
    if (s.boxMin.x > s.boxMax.x) s.boxMin = s.boxMax = {};
    return s;
}

// --- The system ---

void AnimatorSystem3D::invalidate(std::string_view path) {
    if (path.empty()) {
        m_rigs.clear();
        m_animators.clear();
        return;
    }
    m_rigs.erase(std::string(path));
    m_animators.erase(std::string(path));
}

const AnimatorController2D* AnimatorSystem3D::animator(const std::string& path) {
    if (path.empty() || !m_assets) return nullptr;
    if (const auto it = m_animators.find(path); it != m_animators.end()) return it->second.get();
    std::unique_ptr<AnimatorController2D>& out = m_animators[path];
    const assets::AssetInfo* a = m_assets->find(path);
    const std::optional<std::string> text = a ? readTextFile(m_assets->absolutePath(a->path)) : std::nullopt;
    if (!text) {
        log::error("Animator '{}' can't be read", path);
        return nullptr;
    }
    std::vector<std::string> errors;
    out = std::make_unique<AnimatorController2D>(parseAnimator(*text, errors));
    for (std::string& e : checkAnimator(*out)) errors.push_back(std::move(e));
    for (const std::string& e : errors) log::warn("Animator '{}': {}", path, e);
    return out.get();
}

const Rig* AnimatorSystem3D::rig(const std::string& model) {
    if (const auto it = m_rigs.find(model); it != m_rigs.end()) return it->second.get();
    const assets::AssetInfo* a = m_assets && !model.empty() ? m_assets->find(model) : nullptr;
    if (!a || a->type != assets::AssetType::Model) return nullptr; // the Mesh Renderer shows nothing either
    std::unique_ptr<Rig>& out = m_rigs[model];
    std::string error;
    std::optional<assets::ModelData> data =
        assets::importModel(m_assets->absolutePath(a->path), assets::ModelImport::from(a->settings), m_assets->cacheFolder(), &error, assets::ModelForm::Animated);
    if (!data) log::error("Animator 3D: model {}: {}", model, error);
    else if (data->clips.empty()) log::warn("Animator 3D: model {} has no animations in it", model);
    if (data) out = std::make_unique<Rig>(Rig::of(std::move(*data)));
    return out.get();
}

bool AnimatorSystem3D::play(Scene& scene, EntityId e, std::string_view clip, std::optional<float> fade, std::string& error) {
    Animator3D* a = scene.get<Animator3D>(e);
    const MeshRenderer* mesh = scene.get<MeshRenderer>(e);
    if (!a || !mesh) return error = std::format("'{}' has no Animator 3D with a Mesh Renderer", scene.name(e)), false;
    if (!a->animator.empty()) return error = std::format("the Animator 3D of '{}' plays an animator: play_anim goes to one of its states", scene.name(e)), false;
    const Rig* r = rig(mesh->model);
    if (!r || !r->clip(clip)) return error = std::format("the model of '{}' has no animation called '{}'", scene.name(e), clip), false;
    a->clip = clip;
    if (a->runs.empty()) a->runs.emplace_back();
    a->runs[0].tracks.push_back({.name = a->clip, .part = 0.0f, .fade = std::max(fade.value_or(a->fade), 0.0f)}); // from its start, also when it's playing already
    return true;
}

const AnimatorController2D* AnimatorSystem3D::start(Animator3D& a) {
    const AnimatorController2D* ctrl = animator(a.animator);
    if (a.loaded == a.animator) return ctrl;
    a.loaded = a.animator;
    a.params.clear();
    a.runs.clear();
    if (!ctrl) return nullptr;
    for (const auto& p : ctrl->params) a.params.emplace_back(p.name, p.value);
    a.runs.push_back({ctrl->start, {{.name = ctrl->start}}});
    for (const auto& l : ctrl->layers) a.runs.push_back({l.start, {{.name = l.start}}});
    return ctrl;
}

bool AnimatorSystem3D::setParam(Scene& scene, EntityId e, std::string_view name, float value, AnimatorController2D::Param::Type want, std::string& error) {
    Animator3D* a = scene.get<Animator3D>(e);
    const AnimatorController2D* ctrl = a ? start(*a) : nullptr;
    if (!ctrl) return error = "its Animator 3D has no animator that can be read", false;
    return setAnimatorParam(*ctrl, a->params, name, value, want, error);
}

std::optional<float> AnimatorSystem3D::param(Scene& scene, EntityId e, std::string_view name, std::string& error) {
    Animator3D* a = scene.get<Animator3D>(e);
    const AnimatorController2D* ctrl = a ? start(*a) : nullptr;
    if (ctrl)
        for (const auto& [n, v] : a->params)
            if (n == name) return v;
    error = ctrl ? std::format("its animator has no parameter '{}'", name) : "its Animator 3D has no animator that can be read";
    return std::nullopt;
}

bool AnimatorSystem3D::playState(Scene& scene, EntityId e, std::string_view state, std::optional<float> fade, std::string& error) {
    Animator3D* a = scene.get<Animator3D>(e);
    const AnimatorController2D* ctrl = a ? start(*a) : nullptr;
    if (!ctrl) return error = "its Animator 3D has no animator that can be read", false;
    for (usize i = 0; i <= ctrl->layers.size(); ++i) {
        const auto& states = i == 0 ? ctrl->states : ctrl->layers[i - 1].states;
        if (std::ranges::find(states, state, &AnimatorController2D::State::name) == states.end()) continue;
        a->runs[i].state = state;
        a->runs[i].tracks.push_back({.name = std::string(state), .part = 0.0f, .fade = std::max(fade.value_or(a->fade), 0.0f)});
        return true;
    }
    return error = std::format("its animator has no state '{}'", state), false;
}

namespace {

// The clips a track shows now, and how much each counts: one, or the two on either side of a blend's parameter.
struct Mix {
    const assets::ModelClip* clip[2] = {};
    float second = 0.0f;  // how much the second counts
    float seconds = 0.0f; // once round
    bool loop = true;
    float speed = 1.0f;
};

Mix mixOf(const Rig& rig, const Animator3D& a, const std::vector<AnimatorController2D::State>* states, const std::string& name) {
    Mix m;
    if (!states) { // just a clip
        m.clip[0] = rig.clip(name);
        m.loop = a.loop;
    } else {
        const auto s = std::ranges::find(*states, name, &AnimatorController2D::State::name);
        if (s == states->end()) return m;
        m.loop = s->loop;
        m.speed = s->speed;
        if (s->blend.empty() || s->points.empty()) {
            m.clip[0] = s->clip.empty() ? nullptr : rig.clip(s->clip);
        } else {
            float v = 0.0f;
            for (const auto& [n, value] : a.params)
                if (n == s->blend) v = value;
            usize next = 0;
            while (next < s->points.size() && s->points[next].at <= v) ++next;
            const usize from = next > 0 ? next - 1 : 0, to = std::min(next, s->points.size() - 1);
            m.clip[0] = rig.clip(s->points[from].clip);
            if (const float gap = s->points[to].at - s->points[from].at; gap > 0.0f && m.clip[0]) {
                m.second = (v - s->points[from].at) / gap;
                m.clip[1] = m.second > 0.0f ? rig.clip(s->points[to].clip) : nullptr;
            }
        }
    }
    if (m.clip[0]) m.seconds = m.clip[1] ? math::lerp(m.clip[0]->seconds, m.clip[1]->seconds, m.second) : m.clip[0]->seconds;
    return m;
}

float headingOf(quat turn) { return 2.0f * std::atan2(turn.y, turn.w); } // how far a rotation goes around the up axis, whatever else it does
float shortWay(float angle) { return std::remainder(angle, math::kTwoPi); }

} // namespace

void AnimatorSystem3D::pose(Scene& scene, EntityId e, Animator3D& a, const Rig& rig, float dt, std::vector<Event>& events) {
    const AnimatorController2D* ctrl = a.animator.empty() ? nullptr : start(a);
    if (!a.animator.empty() && !ctrl) return;
    if (!ctrl) {
        if (!a.loaded.empty()) { // it had an animator
            a.loaded.clear();
            a.runs.clear();
            a.params.clear();
        }
        if (a.runs.size() != 1) a.runs.assign(1, {});
        std::vector<Animator3D::Track>& tracks = a.runs[0].tracks;
        if (tracks.empty()) tracks.push_back({.name = a.clip}); // the first one starts at once
        else if (tracks.back().name != a.clip) tracks.push_back({.name = a.clip, .part = 0.0f, .fade = std::max(a.fade, 0.0f)});
    }
    const Pose rest = restPose(rig);
    const i32 root = !a.rootMotion ? -1 : !a.rootJoint.empty() ? rig.node(a.rootJoint) : rig.joints.empty() ? -1 : static_cast<i32>(rig.joints[0].node);
    Pose out = rest;
    Motion gone;
    // The root joint's parent in the model's space, where up is up: many skeletons are made lying down.
    const i32 above = root >= 0 ? rig.nodes[static_cast<usize>(root)].parent : -1;
    const mat4 base = above >= 0 ? nodePlaces(rig, rest)[static_cast<usize>(above)] : mat4::identity(), toBase = math::inverse(base);
    quat stands; // its rotation
    for (i32 n = above; n >= 0; n = rig.nodes[static_cast<usize>(n)].parent) stands = rig.nodes[static_cast<usize>(n)].rotation * stands;

    for (usize i = 0; i < a.runs.size(); ++i) {
        Animator3D::Run& run = a.runs[i];
        const auto* states = !ctrl ? nullptr : i == 0 ? &ctrl->states : &ctrl->layers[i - 1].states;
        if (ctrl) { // transitions: from any state first, then from this one, in the file's order; one a frame
            const auto& transitions = i == 0 ? ctrl->transitions : ctrl->layers[i - 1].transitions;
            const Animator3D::Track& now = run.tracks.back();
            const Mix mix = mixOf(rig, a, states, run.state);
            const bool ended = mix.clip[0] && now.phase >= 1.0f - 1e-4f;
            for (const bool any : {true, false}) {
                const auto taken = std::ranges::find_if(transitions, [&](const auto& t) {
                    return (any ? t.from == "Any" && t.to != run.state : t.from == run.state) && conditionsHold(*ctrl, a.params, t.conditions, ended);
                });
                if (taken == transitions.end()) continue;
                for (const auto& c : taken->conditions) // triggers are used up
                    if (const auto* p = ctrl->param(c.param); p && p->type == AnimatorController2D::Param::Type::Trigger)
                        for (auto& [n, v] : a.params)
                            if (n == c.param) v = 0.0f;
                run.state = taken->to;
                run.tracks.push_back({.name = taken->to, .part = 0.0f, .fade = taken->fade >= 0.0f ? taken->fade : std::max(a.fade, 0.0f)});
                break;
            }
        }
        Pose shown = out; // what this one's tracks make, over what's under it
        Motion went;
        for (usize k = 0; k < run.tracks.size(); ++k) {
            Animator3D::Track& t = run.tracks[k];
            const Mix mix = mixOf(rig, a, states, t.name);
            const float before = t.phase, step = dt * a.speed * mix.speed;
            t.time += step;
            if (mix.seconds > 0.0f) t.phase += step / mix.seconds;
            if (t.part < 1.0f) t.part = t.fade > 0.0f ? std::min(1.0f, t.part + dt / t.fade) : 1.0f;
            const float part = k == 0 ? 1.0f : t.part * t.part * (3.0f - 2.0f * t.part);
            const auto secondsAt = [&](const assets::ModelClip& c, float phase) { return clipTime(c, phase * c.seconds, mix.loop); };
            Pose own = mix.clip[0] ? rest : out; // a state without a clip leaves what's under it
            Motion walked;
            for (usize c = 0; c < 2; ++c) {
                const assets::ModelClip* clip = mix.clip[c];
                if (!clip) continue;
                const float counts = c == 0 ? 1.0f : mix.second;
                Pose at = rest;
                sampleClip(*clip, secondsAt(*clip, t.phase), at);
                if (root >= 0 && i == 0) {
                    // How far the root went since the last frame, round the end of the clip too; and then it stays where the clip began.
                    const auto r = static_cast<usize>(root);
                    Pose was = rest, first = rest, last = rest;
                    sampleClip(*clip, secondsAt(*clip, before), was);
                    sampleClip(*clip, 0.0f, first);
                    sampleClip(*clip, clip->seconds, last);
                    const auto rounds = mix.loop ? std::floor(t.phase) - std::floor(before) : 0.0f;
                    const auto place = [&](const Pose& p) { return math::transformPoint(base, p.places[r].position); };
                    const auto turned = [&](const Pose& p) { return stands * p.places[r].rotation; };
                    const auto heading = [&](const Pose& p) { return shortWay(headingOf(turned(p) * math::conjugate(turned(first)))); };
                    Motion m;
                    m.turn = shortWay(heading(at) - heading(was) + heading(last) * rounds);
                    // The way, turned back by how far the clip had turned: the object itself turns, so its ahead is the clip's first one.
                    const vec3 along = place(at) - place(was) + (place(last) - place(first)) * rounds;
                    m.along = math::rotate(quat::fromAxisAngle({0, 1, 0}, -heading(was)), {along.x, 0, along.z});
                    walked.along += (m.along - walked.along) * counts;
                    walked.turn += (m.turn - walked.turn) * counts;
                    const vec3 now = place(at), start = place(first);
                    const quat upright = quat::fromAxisAngle({0, 1, 0}, -heading(at)) * turned(at);
                    at.places[r].position = math::transformPoint(toBase, {start.x, now.y, start.z});
                    at.places[r].rotation = math::normalize(math::conjugate(stands) * upright);
                }
                blendPose(own, at, counts);
                if (ctrl && part * (c == 0 ? 1.0f - mix.second : mix.second) >= 0.5f && clip->seconds > 0.0f && step > 0.0f) {
                    // Its events since the last frame. The very first frame has those at its start.
                    const float from = t.time <= step ? -1e-4f : before * clip->seconds, to = std::min(t.phase, mix.loop ? t.phase : 1.0f) * clip->seconds;
                    std::vector<std::pair<float, const std::string*>> due;
                    for (const auto& ev : ctrl->events)
                        if (ev.clip == clip->name)
                            for (float when = ev.seconds + (mix.loop ? std::floor(std::max(from, 0.0f) / clip->seconds) * clip->seconds : 0.0f); when <= to && due.size() < 64; when += clip->seconds) {
                                if (when > from) due.emplace_back(when, &ev.name);
                                if (!mix.loop) break;
                            }
                    std::ranges::stable_sort(due, {}, &std::pair<float, const std::string*>::first);
                    for (const auto& [when, what] : due) events.push_back({e, *what});
                }
            }
            blendPose(shown, own, part);
            went.along += (walked.along - went.along) * part;
            went.turn += (walked.turn - went.turn) * part;
        }
        // Whatever is under a track that has taken over fully no longer shows.
        for (usize k = run.tracks.size(); k-- > 1;)
            if (run.tracks[k].part >= 1.0f) {
                run.tracks.erase(run.tracks.begin(), run.tracks.begin() + static_cast<std::ptrdiff_t>(k));
                break;
            }
        if (i == 0) {
            out = std::move(shown);
            gone = went;
            continue;
        }
        const AnimatorController2D::Layer& layer = ctrl->layers[i - 1];
        float counts = 0.0f;
        const auto named = std::ranges::find(a.params, layer.weight, &std::pair<std::string, float>::first);
        counts = named != a.params.end() ? named->second : std::strtof(layer.weight.c_str(), nullptr);
        blendPose(out, shown, std::clamp(counts, 0.0f, 1.0f), rig.from(layer.joint));
    }

    a.nodes = nodePlaces(rig, out);
    Skinning s = skinning(rig, a.nodes);
    a.joints = std::move(s.joints);
    a.boxMin = s.boxMin;
    a.boxMax = s.boxMax;
    if (root < 0 || dt <= 0.0f) return;

    // Root motion: from the space of the root joint's parent, to the world.
    EntityId mover = e; // the object, or the nearest one above it with a Character Controller
    for (EntityId up = e; scene.exists(up); up = scene.parent(up))
        if (scene.has<CharacterController3D>(up)) {
            mover = up;
            break;
        }
    const vec3 way = math::transformDir(scene.worldMatrix(e), gone.along);
    if (CharacterController3D* c = scene.get<CharacterController3D>(mover)) {
        c->velocity.x = way.x / dt; // for the next steps. Falling and jumping stay its own
        c->velocity.z = way.z / dt;
    } else {
        Transform& t = scene.transform(mover);
        t.position += math::transformDir(math::inverse(scene.worldMatrix(scene.parent(mover))), way);
    }
    if (gone.turn != 0.0f) scene.setWorldRotation(mover, quat::fromAxisAngle({0, 1, 0}, gone.turn) * scene.worldRotation(mover));
}

std::vector<AnimatorSystem3D::Event> AnimatorSystem3D::update(Scene& scene, float dt) {
    std::vector<Event> events;
    if (scene.world().count<Animator3D>() == 0) return events;
    for (const EntityId e : scene.all()) {
        Animator3D* a = scene.get<Animator3D>(e);
        const MeshRenderer* mesh = a ? scene.get<MeshRenderer>(e) : nullptr;
        if (!mesh || !a->enabled || !scene.isActiveInHierarchy(e)) continue;
        if (a->model != mesh->model) {
            a->model = mesh->model;
            a->runs.clear();
            a->loaded.clear();
            a->joints.clear();
            a->nodes.clear();
        }
        if (const Rig* r = rig(mesh->model)) pose(scene, e, *a, *r, dt, events);
    }
    if (scene.world().count<JointFollower>() == 0) return events;
    for (const EntityId e : scene.all()) {
        const JointFollower* f = scene.get<JointFollower>(e);
        if (!f || !f->enabled || f->joint.empty()) continue;
        EntityId up = scene.parent(e);
        while (scene.exists(up) && !scene.has<Animator3D>(up)) up = scene.parent(up);
        const Animator3D* a = scene.exists(up) ? scene.get<Animator3D>(up) : nullptr;
        const Rig* r = a ? rig(a->model) : nullptr;
        const i32 node = r ? r->node(f->joint) : -1;
        if (node < 0 || a->nodes.empty()) continue;
        const mat4 world = scene.worldMatrix(up) * a->nodes[static_cast<usize>(node)];
        const vec3 x = world.cols[0].xyz(), y = world.cols[1].xyz(), z = world.cols[2].xyz();
        const vec3 at = math::transformPoint(world, f->offset);
        Transform& t = scene.transform(e);
        const EntityId above = scene.parent(e);
        t.position = math::transformPoint(math::inverse(scene.worldMatrix(above)), at);
        if (math::length(x) > 1e-6f && math::length(y) > 1e-6f && math::length(z) > 1e-6f)
            scene.setWorldRotation(e, quat::fromBasis(math::normalize(x), math::normalize(y), math::normalize(z)) *
                                          quat::fromEuler({math::radians(f->turn.x), math::radians(f->turn.y), math::radians(f->turn.z)}));
    }
    return events;
}

} // namespace ayana::scene
