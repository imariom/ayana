#include "ayana/scene/Animation3D.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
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
    if (path.empty()) m_rigs.clear();
    else m_rigs.erase(std::string(path));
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
    const Rig* r = rig(mesh->model);
    if (!r || !r->clip(clip)) return error = std::format("the model of '{}' has no animation called '{}'", scene.name(e), clip), false;
    a->clip = clip;
    a->tracks.push_back({a->clip, 0.0f, 0.0f, std::max(fade.value_or(a->fade), 0.0f)}); // from its start, also when it's playing already
    return true;
}

void AnimatorSystem3D::pose(Scene& scene, EntityId e, Animator3D& a, const Rig& rig, float dt) {
    (void)scene;
    (void)e;
    if (a.tracks.empty()) a.tracks.push_back({a.clip, 0.0f, 1.0f, 0.0f}); // the first one starts at once
    else if (a.tracks.back().clip != a.clip) a.tracks.push_back({a.clip, 0.0f, 0.0f, std::max(a.fade, 0.0f)});
    for (Animator3D::Track& t : a.tracks) {
        t.time += dt * a.speed;
        if (t.part < 1.0f) t.part = t.fade > 0.0f ? std::min(1.0f, t.part + dt / t.fade) : 1.0f;
    }
    // Whatever is under a track that has taken over fully no longer shows.
    for (usize i = a.tracks.size(); i-- > 1;)
        if (a.tracks[i].part >= 1.0f) {
            a.tracks.erase(a.tracks.begin(), a.tracks.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    Pose out = restPose(rig);
    for (usize i = 0; i < a.tracks.size(); ++i) {
        Pose over = restPose(rig);
        if (const assets::ModelClip* c = rig.clip(a.tracks[i].clip)) sampleClip(*c, clipTime(*c, a.tracks[i].time, a.loop), over);
        const float t = a.tracks[i].part;
        blendPose(out, over, i == 0 ? 1.0f : t * t * (3.0f - 2.0f * t));
    }
    a.nodes = nodePlaces(rig, out);
    Skinning s = skinning(rig, a.nodes);
    a.joints = std::move(s.joints);
    a.boxMin = s.boxMin;
    a.boxMax = s.boxMax;
}

void AnimatorSystem3D::update(Scene& scene, float dt) {
    if (scene.world().count<Animator3D>() == 0) return;
    for (const EntityId e : scene.all()) {
        Animator3D* a = scene.get<Animator3D>(e);
        const MeshRenderer* mesh = a ? scene.get<MeshRenderer>(e) : nullptr;
        if (!mesh || !a->enabled || !scene.isActiveInHierarchy(e)) continue;
        if (a->model != mesh->model) {
            a->model = mesh->model;
            a->tracks.clear();
            a->joints.clear();
            a->nodes.clear();
        }
        if (const Rig* r = rig(mesh->model)) pose(scene, e, *a, *r, dt);
    }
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
        if (math::length(x) > 1e-6f && math::length(y) > 1e-6f && math::length(z) > 1e-6f)
            scene.setWorldRotation(e, quat::fromBasis(math::normalize(x), math::normalize(y), math::normalize(z)) *
                                          quat::fromEuler({math::radians(f->turn.x), math::radians(f->turn.y), math::radians(f->turn.z)}));
    }
}

} // namespace ayana::scene
