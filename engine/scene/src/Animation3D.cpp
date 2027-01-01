#include "ayana/scene/Animation3D.h"

#include "ayana/scene/MotionMatching.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Files.h"
#include "ayana/core/JobSystem.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/scene/Physics3D.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>

namespace ayana::scene {

using math::mat4;
using math::quat;
using math::vec3;
using math::vec4;

// --- Rigs ---

Rig Rig::of(assets::ModelData&& model) { return {std::move(model.nodes), std::move(model.joints), std::move(model.clips), std::move(model.shapes)}; }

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
    for (const assets::ModelShape& s : rig.shapes) p.shapes.push_back(s.rest);
    p.said.assign(p.shapes.size(), false);
    return p;
}

float clipTime(const assets::ModelClip& clip, float seconds, bool loop) {
    if (clip.seconds <= 0.0f || !std::isfinite(seconds)) return 0.0f;
    if (!loop) return std::clamp(seconds, 0.0f, clip.seconds);
    const float t = std::fmod(seconds, clip.seconds);
    return t < 0.0f ? t + clip.seconds : t;
}

namespace {
// Where a channel is at a time: between which of its keys, and how far.
struct AtKeys {
    usize a = 0, b = 0;
    vec4 from, to;
    float gap = 0.0f, t = 0.0f;
    AtKeys(const assets::ModelClip::Channel& c, float seconds) {
        const usize each = c.between == assets::ModelClip::Between::Cubic ? 3 : 1, value = each / 2; // the value's place among a key's
        const auto next = static_cast<usize>(std::upper_bound(c.times.begin(), c.times.end(), seconds) - c.times.begin());
        a = next > 0 ? next - 1 : 0;
        b = std::min(next, c.times.size() - 1);
        from = c.values[a * each + value];
        to = c.values[b * each + value];
        gap = c.times[b] - c.times[a];
        t = gap > 0.0f ? std::clamp((seconds - c.times[a]) / gap, 0.0f, 1.0f) : 0.0f;
    }
    vec4 value(const assets::ModelClip::Channel& c) const {
        using Between = assets::ModelClip::Between;
        if (c.between == Between::Linear) return from + (to - from) * t;
        if (c.between != Between::Cubic || gap <= 0.0f) return from;
        const float t2 = t * t, t3 = t2 * t;
        return from * (2 * t3 - 3 * t2 + 1) + c.values[a * 3 + 2] * (gap * (t3 - 2 * t2 + t)) + to * (3 * t2 - 2 * t3) + c.values[b * 3] * (gap * (t3 - t2));
    }
};
} // namespace

void sampleClip(const assets::ModelClip& clip, float seconds, Pose& pose) {
    using Path = assets::ModelClip::Path;
    using Between = assets::ModelClip::Between;
    for (const assets::ModelClip::Channel& c : clip.shapes) {
        if (c.node >= pose.shapes.size() || c.times.empty()) continue;
        pose.shapes[c.node] = AtKeys(c, seconds).value(c).x;
        pose.said[c.node] = true;
    }
    for (const assets::ModelClip::Channel& c : clip.channels) {
        if (c.node >= pose.places.size() || c.times.empty()) continue;
        const AtKeys at(c, seconds);
        Pose::Place& place = pose.places[c.node];
        if (c.path == Path::Rotation) {
            const quat q{at.from.x, at.from.y, at.from.z, at.from.w}, r{at.to.x, at.to.y, at.to.z, at.to.w};
            if (c.between == Between::Linear) {
                place.rotation = math::slerp(math::normalize(q), math::normalize(r), at.t);
                continue;
            }
        }
        const vec4 v = at.value(c);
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
    for (usize i = 0; part > 0.0f && i < std::min(pose.shapes.size(), to.shapes.size()); ++i) {
        if (!weights.empty() && !to.said[i]) continue;
        pose.shapes[i] += (to.shapes[i] - pose.shapes[i]) * std::min(part, 1.0f);
        if (to.said[i]) pose.said[i] = true;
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

// --- Decals on the skin (D-460) ---

render::ClipMoments momentsOf(const Rig& rig, const assets::ModelClip& clip, bool loop) {
    static std::atomic<u64> ids{0};
    render::ClipMoments m;
    m.id = ++ids;
    m.loop = loop;
    m.count = static_cast<u32>(std::clamp(std::lround(clip.seconds * 24.0f), 1l, 24l));
    m.joints = static_cast<u32>(rig.joints.size());
    for (u32 i = 0; i < m.count; ++i) {
        Pose p = restPose(rig);
        sampleClip(clip, clip.seconds * static_cast<float>(i) / static_cast<float>(loop ? m.count : std::max(m.count - 1, 1u)), p);
        const Skinning s = skinning(rig, nodePlaces(rig, p));
        m.places.insert(m.places.end(), s.joints.begin(), s.joints.end());
        m.boxMin = i == 0 ? s.boxMin : math::min(m.boxMin, s.boxMin);
        m.boxMax = i == 0 ? s.boxMax : math::max(m.boxMax, s.boxMax);
    }
    return m;
}

OnSkin onSkin(const Scene& scene, EntityId decal) {
    const auto animated = [&](EntityId e) {
        const MeshRenderer* m = scene.get<MeshRenderer>(e);
        return m && !m->model.empty() && scene.has<Animator3D>(e);
    };
    const auto under = [&](const auto& self, EntityId e) -> EntityId {
        if (animated(e)) return e;
        for (const EntityId child : scene.children(e))
            if (const EntityId found = self(self, child); scene.exists(found)) return found;
        return kNoEntity;
    };
    OnSkin on;
    for (EntityId e = decal; scene.exists(e); e = scene.parent(e)) {
        if (const EntityId found = e == decal ? kNoEntity : under(under, e); scene.exists(found)) { // the model may be beside it, under what scripts and physics move
            on.character = found;
            return on;
        }
        if (on.joint) continue;
        if (const JointFollower* f = scene.get<JointFollower>(e); f && f->enabled && !f->joint.empty()) {
            on.joint = &f->joint;
            continue;
        }
        const Transform& t = scene.transform(e);
        on.from = math::trs(t.position, t.rotation, t.scale) * on.from;
    }
    return on;
}

mat4 placeOnSkin(const Scene& scene, EntityId decal, const OnSkin& on, std::span<const assets::ModelNode> nodes, std::span<const assets::ModelJoint> joints,
                 std::span<const mat4> pose) {
    const mat4 inModel = math::inverse(scene.worldMatrix(on.character)) * scene.worldMatrix(decal);
    const usize count = std::min(joints.size(), pose.size());
    if (count == 0) return inModel;
    usize best = count;
    if (on.joint) { // it, or what it's part of
        i32 node = -1;
        for (usize i = 0; i < nodes.size() && node < 0; ++i)
            if (nodes[i].name == *on.joint) node = static_cast<i32>(i);
        for (; node >= 0 && best == count; node = nodes[static_cast<usize>(node)].parent)
            for (usize j = 0; j < count && best == count; ++j)
                if (joints[j].node == static_cast<u32>(node)) best = j;
    }
    if (best == count) {
        float nearest = FLT_MAX;
        for (usize j = 0; j < count; ++j) {
            const assets::ModelJoint& joint = joints[j];
            if (joint.boxMin.x > joint.boxMax.x) continue; // nothing follows it
            const mat4 toJoint = joint.toJoint * math::inverse(pose[j]);
            const vec3 at = math::transformPoint(toJoint, inModel.cols[3].xyz()), off = at - math::min(math::max(at, joint.boxMin), joint.boxMax);
            // In the model's own units. Inside several boxes, the one it's the most in the middle of.
            const float scale = math::length(toJoint.cols[0].xyz()), away = (math::length(off) + 0.1f * math::length(at - (joint.boxMin + joint.boxMax) * 0.5f)) / std::max(scale, 1e-12f);
            if (away < nearest) nearest = away, best = j;
        }
        if (best == count) best = 0;
    }
    return math::inverse(pose[best]) * inModel;
}

// --- Inverse kinematics ---

quat turnBetween(vec3 from, vec3 to) {
    if (math::length(from) < 1e-8f || math::length(to) < 1e-8f) return {};
    from = math::normalize(from);
    to = math::normalize(to);
    const float d = math::dot(from, to);
    if (d < -0.999999f) { // right round: about anything across
        const vec3 across = math::cross(std::abs(from.x) < 0.9f ? vec3{1, 0, 0} : vec3{0, 1, 0}, from);
        return quat::fromAxisAngle(math::normalize(across), math::kPi);
    }
    const vec3 c = math::cross(from, to);
    return math::normalize(quat{c.x, c.y, c.z, 1.0f + d});
}

namespace {
quat turnOf(const Rig& rig, const Pose& pose, i32 node) { // in the model's space, without scales
    quat q;
    for (i32 n = node; n >= 0; n = rig.nodes[static_cast<usize>(n)].parent) q = pose.places[static_cast<usize>(n)].rotation * q;
    return math::normalize(q);
}
void setTurn(const Rig& rig, Pose& pose, i32 node, quat turn) {
    pose.places[static_cast<usize>(node)].rotation = math::normalize(math::conjugate(turnOf(rig, pose, rig.nodes[static_cast<usize>(node)].parent)) * turn);
}
vec3 placeOf(const Rig& rig, const Pose& pose, i32 node) {
    vec3 p;
    for (i32 n = node; n >= 0; n = rig.nodes[static_cast<usize>(n)].parent) {
        const Pose::Place& at = pose.places[static_cast<usize>(n)];
        p = at.position + math::rotate(at.rotation, p * at.scale);
    }
    return p;
}
} // namespace

void turnNode(const Rig& rig, Pose& pose, i32 node, quat by) { setTurn(rig, pose, node, by * turnOf(rig, pose, node)); }

bool reachFor(const Rig& rig, Pose& pose, i32 end, vec3 target, float weight, std::optional<vec3> pole) {
    const i32 middle = end >= 0 ? rig.nodes[static_cast<usize>(end)].parent : -1, top = middle >= 0 ? rig.nodes[static_cast<usize>(middle)].parent : -1;
    if (top < 0) return false;
    const vec3 a = placeOf(rig, pose, top), b = placeOf(rig, pose, middle), c = placeOf(rig, pose, end);
    const float upper = math::length(b - a), lower = math::length(c - b);
    if (upper < 1e-5f || lower < 1e-5f || !(weight > 0.0f)) return true;
    target = c + (target - c) * std::min(weight, 1.0f);
    const vec3 to = target - a;
    const float away = std::clamp(math::length(to), std::abs(upper - lower) + 1e-4f, (upper + lower) * 0.9999f); // never quite straight, so it knows which way to bend
    const vec3 along = math::length(to) > 1e-6f ? math::normalize(to) : math::normalize(c - a);
    // Which way the middle goes out: where the pole is, or where it is now.
    vec3 out = (pole ? *pole : b) - a;
    out = out - along * math::dot(out, along);
    if (math::length(out) < 1e-4f * upper) { // straight: a knee goes ahead, as +Z
        out = vec3{0, 0, 1} - along * along.z;
        if (math::length(out) < 1e-3f) out = vec3{0, 1, 0} - along * along.y;
    }
    out = math::normalize(out);
    const float cosine = std::clamp((upper * upper + away * away - lower * lower) / (2.0f * upper * away), -1.0f, 1.0f);
    const vec3 knee = a + along * (upper * cosine) + out * (upper * std::sqrt(1.0f - cosine * cosine)), hand = a + along * away;
    const quat keeps = turnOf(rig, pose, end);
    turnNode(rig, pose, top, turnBetween(b - a, knee - a));
    const vec3 b2 = placeOf(rig, pose, middle), c2 = placeOf(rig, pose, end);
    turnNode(rig, pose, middle, turnBetween(c2 - b2, hand - b2));
    setTurn(rig, pose, end, keeps);
    return true;
}

void lookToward(const Rig& rig, Pose& pose, i32 joint, vec3 target, float weight, float limit) {
    if (joint < 0 || !(weight > 0.0f)) return;
    const Pose rest = restPose(rig);
    const vec3 ahead = math::rotate(turnOf(rig, pose, joint) * math::conjugate(turnOf(rig, rest, joint)), {0, 0, 1});
    const quat whole = turnBetween(ahead, target - placeOf(rig, pose, joint));
    const float angle = 2.0f * std::acos(std::clamp(whole.w, -1.0f, 1.0f));
    if (angle < 1e-5f) return;
    turnNode(rig, pose, joint, math::slerp({}, whole, std::min(1.0f, limit / angle) * std::min(weight, 1.0f)));
}

// --- The system ---

void AnimatorSystem3D::invalidate(std::string_view path) {
    m_moments.clear();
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
    else if (data->clips.empty() && data->shapes.empty()) log::warn("Animator 3D: model {} has no animations in it", model);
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
    a.onlyClip = -1;
    const bool only = a.shown.empty() && a.aims.empty() && !a.rootMotion;
    // While a timeline shows another clip all the way (D-365), its own waits.
    const std::vector<Animator3D::Shown> held = std::exchange(a.shown, {});
    const float passing = dt;
    if (!held.empty() && held.back().part >= 1.0f && !held.back().clip.empty()) dt = 0.0f;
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
            if (a.startAnywhere && t.time == 0.0f && t.part >= 1.0f && run.tracks.size() == 1) t.phase = static_cast<float>((e.bits() * 0x9E3779B97F4A7C15ull) >> 40) / 16777216.0f; // even over the clip, whatever the objects' numbers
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
                    const float from = t.time <= step && before == 0.0f ? -1e-4f : before * clip->seconds, to = std::min(t.phase, mix.loop ? t.phase : 1.0f) * clip->seconds;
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

    if (!held.empty()) {
        const Pose own = out;
        for (const Animator3D::Shown& h : held) {
            const assets::ModelClip* clip = h.clip.empty() ? nullptr : rig.clip(h.clip);
            Pose at = clip ? rest : own;
            if (clip) {
                sampleClip(*clip, clipTime(*clip, h.seconds, h.loop), at);
                if (root >= 0) { // Root Motion: it stays where the clip began, and the timeline's own keys move the object
                    Pose first = rest;
                    sampleClip(*clip, 0.0f, first);
                    const auto r = static_cast<usize>(root);
                    const vec3 now = math::transformPoint(base, at.places[r].position), start = math::transformPoint(base, first.places[r].position);
                    at.places[r].position = math::transformPoint(toBase, {start.x, now.y, start.z});
                }
            }
            blendPose(out, at, h.part);
        }
    }

    if (only && a.runs.size() == 1 && a.runs[0].tracks.size() == 1) {
        const Animator3D::Track& t = a.runs[0].tracks[0];
        const Mix mix = mixOf(rig, a, ctrl ? &ctrl->states : nullptr, t.name);
        if (const assets::ModelClip* clip = mix.clip[1] && mix.second > 0.98f ? mix.clip[1] : mix.clip[1] && mix.second > 0.02f ? nullptr : mix.clip[0]; clip && t.part >= 1.0f) {
            a.onlyClip = static_cast<i32>(clip - rig.clips.data());
            a.onlyPhase = t.phase;
            a.onlyLoop = mix.loop;
        }
    }
    if (FootPlacement* feet = scene.get<FootPlacement>(e); feet && feet->enabled) a.onlyClip = -1, placeFeet(scene, e, *feet, rig, out, passing);
    if (!a.aims.empty()) {
        const mat4 toModel = math::inverse(scene.worldMatrix(e));
        for (const Animator3D::Aim& aim : a.aims) {
            const i32 joint = rig.node(aim.joint);
            const vec3 point = math::transformPoint(toModel, aim.point);
            if (aim.look) lookToward(rig, out, joint, point, aim.weight, aim.limit);
            else reachFor(rig, out, joint, point, aim.weight, aim.pole ? std::optional(math::transformPoint(toModel, *aim.pole)) : std::nullopt);
        }
        a.aims.clear();
    }

    a.nodes = nodePlaces(rig, out);
    a.morphs = out.shapes;
    Skinning s = skinning(rig, a.nodes);
    a.joints = std::move(s.joints);
    a.boxMin = s.boxMin;
    a.boxMax = s.boxMax;
    if (root < 0 || dt <= 0.0f) return;
    move(scene, e, gone, dt);
}

void AnimatorSystem3D::move(Scene& scene, EntityId e, const Motion& gone, float dt) const {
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

void AnimatorSystem3D::placeFeet(const Scene& scene, EntityId e, FootPlacement& f, const Rig& rig, Pose& pose, float dt) const {
    const i32 feet[2] = {rig.node(f.leftFoot), rig.node(f.rightFoot)};
    const mat4 world = scene.worldMatrix(e), toModel = math::inverse(world);
    const float ground = world.cols[3].y, soon = f.speed > 0.0f ? 1.0f - std::exp(-std::max(dt, 0.0f) * f.speed) : 1.0f;
    EntityId body = e; // what it mustn't stand on: itself
    bool inAir = false;
    for (EntityId up = e; scene.exists(up); up = scene.parent(up))
        if (scene.has<Collider3D>(up)) {
            body = up;
            if (const CharacterController3D* c = scene.get<CharacterController3D>(up)) inAir = !c->onGround;
            break;
        }
    const vec3 upward = math::transformDir(toModel, {0, 1, 0}); // one unit up in the world
    vec3 stands[2];
    float lowest = 0.0f;
    for (usize i = 0; i < 2; ++i) {
        if (feet[i] < 0) continue;
        stands[i] = placeOf(rig, pose, feet[i]);
        const vec3 at = math::transformPoint(world, stands[i]);
        float height = 0.0f;
        vec3 slope{0, 1, 0};
        if (m_physics && !inAir)
            if (const auto hit = m_physics->raycast({at.x, ground + f.reach, at.z}, {at.x, ground - f.reach, at.z}, {.ignore = body}); hit && hit->normal.y > 0.3f) {
                height = hit->point.y - ground;
                slope = hit->normal;
            }
        f.heights[i] += (height - f.heights[i]) * soon;
        f.slopes[i] = math::normalize(f.slopes[i] + (slope - f.slopes[i]) * soon);
        lowest = std::min(lowest, f.heights[i]);
    }
    if (!(f.weight > 0.0f)) return;
    const float weight = std::min(f.weight, 1.0f);
    // The hips come down so that the lower foot gets there; the other knee bends.
    f.hips += (lowest - f.hips) * soon;
    i32 hips = -1;
    for (const i32 foot : feet)
        for (i32 n = foot, k = 0; n >= 0 && k < 3; ++k) hips = n = rig.nodes[static_cast<usize>(n)].parent;
    if (hips >= 0 && f.hips < -1e-5f) {
        const i32 above = rig.nodes[static_cast<usize>(hips)].parent;
        const mat4 parent = above >= 0 ? nodePlaces(rig, pose)[static_cast<usize>(above)] : mat4::identity();
        pose.places[static_cast<usize>(hips)].position += math::transformDir(math::inverse(parent), upward * (f.hips * weight));
    }
    for (usize i = 0; i < 2; ++i) {
        if (feet[i] < 0) continue;
        reachFor(rig, pose, feet[i], stands[i] + upward * (f.heights[i] * weight));
        if (f.turnFeet) turnNode(rig, pose, feet[i], turnBetween(upward, math::normalize(math::transformDir(toModel, math::normalize(vec3{0, 1, 0} + (f.slopes[i] - vec3{0, 1, 0}) * weight)))));
    }
}

// The object's model, when it's to be animated. Another one than before begins afresh.
const Rig* AnimatorSystem3D::ready(Scene& scene, EntityId e) {
    Animator3D* a = scene.get<Animator3D>(e);
    const MeshRenderer* mesh = a ? scene.get<MeshRenderer>(e) : nullptr;
    if (!mesh || !a->enabled || !scene.isActiveInHierarchy(e)) return nullptr;
    if (a->model != mesh->model) {
        a->model = mesh->model;
        a->runs.clear();
        a->loaded.clear();
        a->joints.clear();
        a->morphs.clear();
        a->nodes.clear();
    }
    return rig(mesh->model);
}

void AnimatorSystem3D::show(Scene& scene, EntityId e) {
    std::vector<Event> ignored;
    if (const Rig* r = ready(scene, e)) {
        scene.get<Animator3D>(e)->moments = nullptr;
        pose(scene, e, *scene.get<Animator3D>(e), *r, 0.0f, ignored);
    }
}

std::vector<AnimatorSystem3D::Event> AnimatorSystem3D::update(Scene& scene, float dt) {
    std::vector<Event> events;
    if (scene.world().count<Animator3D>() == 0) return events;
    AYANA_PROFILE_SCOPE_IN(Game, "Animation 3D");
    stickDecals(scene, false); // to the pose they were placed on
    // Those that only change themselves are posed by several threads at once (D-386): a crowd. The others move objects, or ask physics and the
    // scene. What's looked up and kept for all is looked up here first.
    struct Own {
        EntityId entity;
        Animator3D* animator;
        const Rig* rig;
        std::vector<Event> events;
    };
    std::vector<Own> own;
    for (const EntityId e : scene.all()) {
        const Rig* r = ready(scene, e);
        if (!r) continue;
        Animator3D* a = scene.get<Animator3D>(e);
        a->moments = nullptr;
        if (MotionMatcher* m = scene.get<MotionMatcher>(e); m && m->enabled && a->shown.empty() && match(scene, e, *a, *m, *r, dt)) continue;
        if (!a->rootMotion && a->aims.empty() && !scene.get<FootPlacement>(e)) {
            if (!a->animator.empty()) start(*a);
            own.push_back({e, a, r, {}});
        } else {
            pose(scene, e, *a, *r, dt, events);
        }
    }
    sharedWorkers().parallelFor(static_cast<u32>(own.size()), 16, [&](u32 begin, u32 end) {
        for (u32 i = begin; i < end; ++i) pose(scene, own[i].entity, *own[i].animator, *own[i].rig, dt, own[i].events);
    });
    for (Own& o : own) events.insert(events.end(), std::make_move_iterator(o.events.begin()), std::make_move_iterator(o.events.end()));
    bool pictures = false; // whether far ones may be (D-464)
    if (scene.world().count<PostProcessing3D>() > 0)
        for (const EntityId e : scene.all())
            if (const PostProcessing3D* p = scene.get<PostProcessing3D>(e); p && p->enabled && p->farPictures > 0.0f) pictures = true;
    for (const Own& o : own) {
        Animator3D& a = *o.animator;
        if (!pictures || a.onlyClip < 0) {
            a.moments = nullptr;
            continue;
        }
        auto& clips = m_moments[o.rig];
        clips.resize(o.rig->clips.size());
        auto& m = clips[static_cast<usize>(a.onlyClip)][a.onlyLoop ? 1 : 0];
        if (!m) m = std::make_shared<const render::ClipMoments>(momentsOf(*o.rig, o.rig->clips[static_cast<usize>(a.onlyClip)], a.onlyLoop));
        a.moments = m;
    }
    followJoints(scene);
    stickDecals(scene, true);
    return events;
}

void AnimatorSystem3D::stickDecals(Scene& scene, bool hanging) {
    if (scene.world().count<Decal>() == 0) return;
    scene.world().view<Decal>().each([&](EntityId e, Decal& d) {
        if (!d.onCharacter) return;
        const OnSkin on = onSkin(scene, e);
        if (!scene.exists(on.character) || (on.joint && !hanging)) return;
        const std::vector<mat4>& now = scene.get<Animator3D>(on.character)->joints; // empty: at rest, as the editor shows it
        if (!now.empty() && d.stuckTo == on.character && std::memcmp(&d.stuckFrom, &on.from, sizeof(mat4)) == 0) return;
        const Rig* r = rig(scene.get<MeshRenderer>(on.character)->model);
        if (!r || r->joints.empty()) return;
        d.stuckAt = placeOnSkin(scene, e, on, r->nodes, r->joints, now.size() == r->joints.size() ? now : skinning(*r, nodePlaces(*r, restPose(*r))).joints);
        d.stuckTo = on.character;
        d.stuckFrom = on.from;
    });
}

void AnimatorSystem3D::followJoints(Scene& scene) {
    if (scene.world().count<JointFollower>() == 0) return;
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
        if (f->turns && math::length(x) > 1e-6f && math::length(y) > 1e-6f && math::length(z) > 1e-6f)
            scene.setWorldRotation(e, quat::fromBasis(math::normalize(x), math::normalize(y), math::normalize(z)) *
                                          quat::fromEuler({math::radians(f->turn.x), math::radians(f->turn.y), math::radians(f->turn.z)}));
    }
}

bool AnimatorSystem3D::match(Scene& scene, EntityId e, Animator3D& a, MotionMatcher& m, const Rig& rig, float dt) {
    const MotionSettings settings{.idle = m.idleClip, .walk = m.walkClip, .run = m.runClip, .hips = m.hips, .leftFoot = m.leftFoot, .rightFoot = m.rightFoot,
                                  .walkSpeed = m.walkSpeed, .runSpeed = m.runSpeed, .seconds = std::clamp(m.librarySeconds, 10.0f, 7200.0f)};
    const std::string key = std::format("{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", a.model, settings.idle, settings.walk, settings.run, settings.hips, settings.leftFoot,
                                        settings.rightFoot, settings.walkSpeed, settings.runSpeed, settings.seconds);
    auto found = m_motion.find(key);
    if (found == m_motion.end()) // made once for each model and settings, off the main thread
        found = m_motion.emplace(key, std::async(std::launch::async, [rig, settings] {
                                          auto db = std::make_shared<MotionDatabase>(MotionDatabase::build(rig, settings));
                                          if (!db->ok()) log::warn("Motion Matching: {}", db->error());
                                          else log::info("Motion Matching: a library of {} frames ({:.0f} s)", db->frames(), static_cast<double>(db->frames()) / MotionDatabase::kRate);
                                          return std::shared_ptr<const MotionDatabase>(std::move(db));
                                      }).share()).first;
    if (found->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    const MotionDatabase* db = found->second.get().get();
    if (!db || !db->ok()) return false;
    const u32 last = db->frames() - 1;

    // The path it's asked for: its velocity eases toward Desired Velocity (halfway in Responsiveness seconds), and it
    // turns to face that way at the same pace. Where that takes it in a third, two thirds and a second, in its own space.
    const vec3 forward = math::rotate(scene.worldRotation(e), {0, 0, 1});
    const float yaw = std::atan2(forward.x, forward.z);
    const vec3 want{m.desiredVelocity.x, 0.0f, m.desiredVelocity.z};
    const float k = 0.6931472f / std::max(m.responsiveness, 0.01f);
    m.velocity += (want - m.velocity) * (1.0f - std::exp(-k * dt));
    const float wantYaw = math::length(want) > 0.1f ? std::atan2(want.x, want.z) : math::length(m.velocity) > 0.1f ? std::atan2(m.velocity.x, m.velocity.z) : yaw;
    std::array<float, 12> path{};
    const float c = std::cos(-yaw), s = std::sin(-yaw);
    for (usize i = 0; i < 3; ++i) {
        const float t = static_cast<float>(i + 1) / 3.0f, eased = 1.0f - std::exp(-k * t);
        const vec3 p = m.velocity * t + (want - m.velocity) * (t - eased / k);
        path[i * 2] = p.x * c + p.z * s;
        path[i * 2 + 1] = -p.x * s + p.z * c;
        const float turned = std::remainder(wantYaw - yaw, math::kTwoPi) * eased;
        path[6 + i * 2] = std::sin(turned);
        path[6 + i * 2 + 1] = std::cos(turned);
    }

    // A search each tenth of a second, at once when asked for something new, and when it's near the library's end.
    m.untilSearch -= dt;
    const u32 now = static_cast<u32>(std::clamp(m.frame, 0.0f, static_cast<float>(last)));
    if (m.frame < 0.0f || m.untilSearch <= 0.0f || math::length(want - m.asked) > 0.5f || !db->searchable(now)) {
        const auto q = db->query(now, path);
        const auto start = std::chrono::steady_clock::now();
        float best = 0.0f;
        const u32 next = db->search(q, best, &m.compared, m.frame >= 0.0f ? now : ~0u);
        m.searchMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
        ++m.searches;
        const float stay = m.frame >= 0.0f && db->searchable(now) ? db->cost(now, q) : FLT_MAX;
        if (m.frame < 0.0f) {
            m.frame = static_cast<float>(next);
            m.before = -1.0f;
            m.fade = 1.0f;
        } else if ((next + 3 < now || next > now + 3) && best < stay * 0.9f) { // somewhere else, and enough better: fade to it
            m.before = m.frame;
            m.frame = static_cast<float>(next);
            m.fade = 0.0f;
            ++m.jumps;
        }
        m.untilSearch = 0.1f;
        m.asked = want;
    }

    // On by the frame's time; the object moves as the figure in the library does.
    const MotionDatabase::Frame was = db->at(m.frame);
    m.frame = std::min(m.frame + dt * MotionDatabase::kRate, static_cast<float>(last));
    if (m.before >= 0.0f) m.before = std::min(m.before + dt * MotionDatabase::kRate, static_cast<float>(last));
    m.fade = std::min(1.0f, m.fade + dt / 0.2f);
    const MotionDatabase::Frame is = db->at(m.frame);
    Motion gone;
    {
        const float wc = std::cos(-was.heading), ws = std::sin(-was.heading), x = is.x - was.x, z = is.z - was.z;
        gone.along = {x * wc + z * ws, 0.0f, -x * ws + z * wc};
        gone.turn = std::remainder(is.heading - was.heading, math::kTwoPi);
    }
    Pose out = db->pose(m.frame);
    if (m.before >= 0.0f && m.fade < 1.0f) {
        Pose from = db->pose(m.before);
        blendPose(from, out, m.fade * m.fade * (3.0f - 2.0f * m.fade));
        out = std::move(from);
    }
    if (m.fade >= 1.0f) m.before = -1.0f;
    if (FootPlacement* feet = scene.get<FootPlacement>(e); feet && feet->enabled) placeFeet(scene, e, *feet, rig, out, dt);
    a.nodes = nodePlaces(rig, out);
    a.morphs = out.shapes;
    Skinning skin = skinning(rig, a.nodes);
    a.joints = std::move(skin.joints);
    a.boxMin = skin.boxMin;
    a.boxMax = skin.boxMax;
    if (dt > 0.0f) move(scene, e, gone, dt);
    return true;
}

} // namespace ayana::scene
