#include "ayana/scene/SpineImport.h"

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/Files.h"
#include "ayana/scene/Components.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <set>

namespace ayana::scene {
namespace {

using assets::SpineAnimation;
using assets::SpineBone;
using assets::SpineConstraint;
using assets::SpineFile;
using assets::SpineShape;
using assets::SpineSlot;
using math::vec2;
using math::vec4;

constexpr float kDegree = math::kPi / 180.0f;

vec2 way(float degrees) { return {std::cos(degrees * kDegree), std::sin(degrees * kDegree)}; }
float angleOf(vec2 v) { return std::atan2(v.y, v.x) / kDegree; }
float shortWay(float degrees) { return degrees - 360.0f * std::round(degrees / 360.0f); }
Place2D turned(const Place2D& p, float degrees) { // where it is
    const Place2D by{way(degrees), way(degrees + 90.0f), {}};
    return {by.way(p.x), by.way(p.y), p.at};
}

// Poses the skeleton: each bone's own values, placed on its parent as it inherits, and the constraints in their order.
class Poser {
public:
    Poser(const SpineFile& file, const SpineAnimation* animation, float time) : m_file(file) {
        for (const SpineBone& b : file.bones) {
            m_values.emplace_back();
            std::ranges::copy(b.setup, m_values.back().begin());
            m_inherit.push_back(b.inherit);
        }
        std::vector<std::array<float, SpineConstraint::kValues>> settings;
        for (const SpineConstraint& c : file.constraints) {
            settings.emplace_back();
            std::ranges::copy(c.setup, settings.back().begin());
        }
        if (animation) {
            for (const SpineAnimation::Track& t : animation->bones) {
                float& v = m_values[static_cast<usize>(t.of)][t.value];
                if (t.channel.keys.empty() || time < t.channel.keys.front().time) continue; // as it's set up
                const float now = t.channel.at(time, 0.0f);
                v = t.value == SpineBone::ScaleX || t.value == SpineBone::ScaleY ? v * now : v + now; // keys are on top of the setup
            }
            for (const SpineAnimation::Track& t : animation->constraints) {
                float& v = settings[static_cast<usize>(t.of)][t.value];
                v = t.channel.at(time, v);
            }
        }
        m_places.resize(file.bones.size());
        placeAll();
        for (usize i = 0; i < file.constraints.size(); ++i) {
            const SpineConstraint& c = file.constraints[i];
            const auto of = std::span<const float>(settings[i]);
            if (c.kind == SpineConstraint::Kind::Reach) reach(c, of);
            else if (c.kind == SpineConstraint::Kind::Along) along(c, of, animation, time);
            else follow(c, of);
        }
    }

    std::vector<Place2D> places() && { return std::move(m_places); }

private:
    using Inherit = SpineBone::Inherit;
    using C = SpineConstraint;

    // A bone's own turn, size and slant.
    static Place2D own(const std::array<float, SpineBone::kValues>& v) {
        return {way(v[SpineBone::Rotation] + v[SpineBone::ShearX]) * v[SpineBone::ScaleX],
                way(v[SpineBone::Rotation] + 90.0f + v[SpineBone::ShearY]) * v[SpineBone::ScaleY], {v[SpineBone::X], v[SpineBone::Y]}};
    }

    void place(usize i) {
        const auto& v = m_values[i];
        const Place2D mine = own(v);
        const i32 parent = m_file.bones[i].parent;
        if (parent < 0) {
            m_places[i] = mine;
            return;
        }
        const Place2D& p = m_places[static_cast<usize>(parent)];
        Place2D& out = m_places[i];
        const vec2 at = p.point(mine.at);
        switch (m_inherit[i]) {
        case Inherit::Normal: out = p * mine; break;
        case Inherit::OnlyTranslation: out = mine; break;
        case Inherit::NoRotationOrReflection: { // the parent's size along its own directions, without its turn
            const float along = math::length(p.x), across = along > 1e-6f ? std::abs(p.area()) / along : 0.0f;
            const float turn = angleOf(p.x);
            const auto sized = [&](vec2 w) {
                const vec2 r = way(turn), u = way(turn + 90.0f);
                return r * (math::dot(w, r) * along) + u * (math::dot(w, u) * across);
            };
            out = {sized(mine.x), sized(mine.y), {}};
            break;
        }
        case Inherit::NoScale:
        case Inherit::NoScaleOrReflection: { // the parent's turn alone
            vec2 x = p.way(way(v[SpineBone::Rotation]));
            x = math::length(x) > 1e-6f ? math::normalize(x) : way(v[SpineBone::Rotation]);
            vec2 y{-x.y, x.x};
            if (m_inherit[i] == Inherit::NoScale && p.area() < 0.0f) y = y * -1.0f;
            const Place2D axes{x, y, {}};
            out = {axes.way(way(v[SpineBone::ShearX]) * v[SpineBone::ScaleX]), axes.way(way(90.0f + v[SpineBone::ShearY]) * v[SpineBone::ScaleY]), {}};
            break;
        }
        }
        out.at = at;
    }

    void placeAll() {
        for (usize i = 0; i < m_places.size(); ++i) place(i);
    }

    Place2D parentOf(usize bone) const {
        const i32 p = m_file.bones[bone].parent;
        return p >= 0 ? m_places[static_cast<usize>(p)] : Place2D{};
    }

    // Turns a bone by so much of what it's on.
    void turn(usize bone, vec2 has, vec2 wants, float mix) {
        if (math::length(has) < 1e-6f || math::length(wants) < 1e-6f) return;
        if (m_inherit[bone] == Inherit::Normal) { // in its parent, which may be mirrored or slanted
            const Place2D in = parentOf(bone).inverse();
            has = in.way(has), wants = in.way(wants);
        }
        m_values[bone][SpineBone::Rotation] += shortWay(angleOf(wants) - angleOf(has)) * mix;
        placeAll();
    }

    void reach(const C& c, std::span<const float> set) {
        const float mix = set[C::Mix];
        if (!(mix > 0.0f)) return;
        const vec2 target = m_places[static_cast<usize>(c.target)].at;
        const auto upper = static_cast<usize>(c.bones[0]);
        if (c.bones.size() == 1) {
            const Place2D before = m_places[upper];
            const vec2 to = target - before.at;
            turn(upper, before.x, to, mix);
            const float has = math::length(before.x) * m_file.bones[upper].length, wants = math::length(to);
            if (has > 1e-4f && ((set[C::Stretch] > 0.5f && wants > has) || (set[C::Compress] > 0.5f && wants < has))) {
                const float by = 1.0f + (wants / has - 1.0f) * mix;
                m_values[upper][SpineBone::ScaleX] *= by;
                if (c.uniform) m_values[upper][SpineBone::ScaleY] *= by;
                placeAll();
            }
            return;
        }
        const auto lower = static_cast<usize>(c.bones[1]);
        const float upperBefore = m_values[upper][SpineBone::Rotation], lowerBefore = m_values[lower][SpineBone::Rotation];
        const vec2 tip{m_file.bones[lower].length, 0.0f};
        // Several times over: when what they're on isn't sized evenly, a bone's length changes as it turns.
        for (int again = 0; again < 3; ++again) {
            const vec2 a = m_places[upper].at, b = m_places[lower].at, e = m_places[lower].point(tip);
            const float one = math::length(b - a), two = math::length(e - b);
            if (one < 1e-4f) return;
            const vec2 to = target - a;
            float far = math::length(to);
            if (far < 1e-6f) return;
            const vec2 along = to / far;
            const float whole = one + two;
            if (const float soft = set[C::Softness] * math::length(parentOf(upper).x); soft > 1e-4f && far > whole - soft) // slows down before it's straight
                far = whole - soft * std::exp(-(far - (whole - soft)) / soft);
            if (set[C::Stretch] > 0.5f && math::length(to) > whole && again == 0) {
                const float by = 1.0f + (math::length(to) / whole - 1.0f) * mix;
                m_values[upper][SpineBone::ScaleX] *= by;
                if (c.uniform) m_values[upper][SpineBone::ScaleY] *= by;
                placeAll();
                continue;
            }
            far = std::clamp(far, std::abs(one - two), whole);
            const float side = (set[C::Bend] > 0.5f) == (parentOf(upper).area() >= 0.0f) ? -1.0f : 1.0f; // of the line to the target, its left
            const float k = far > 1e-6f ? std::clamp((one * one + far * far - two * two) / (2.0f * one * far), -1.0f, 1.0f) : 0.0f;
            const vec2 elbow = a + along * (one * k) + vec2{-along.y, along.x} * (side * one * std::sqrt(1.0f - k * k)), end = a + along * far;
            turn(upper, b - a, elbow - a, 1.0f);
            turn(lower, m_places[lower].point(tip) - m_places[lower].at, end - m_places[lower].at, 1.0f);
        }
        if (mix < 1.0f) {
            m_values[upper][SpineBone::Rotation] = upperBefore + shortWay(m_values[upper][SpineBone::Rotation] - upperBefore) * mix;
            m_values[lower][SpineBone::Rotation] = lowerBefore + shortWay(m_values[lower][SpineBone::Rotation] - lowerBefore) * mix;
            placeAll();
        }
    }

    // A bone goes to a place in the skeleton: its own values are what that takes.
    void setPlace(usize bone, const Place2D& to) {
        const Place2D local = parentOf(bone).inverse() * to;
        auto& v = m_values[bone];
        v[SpineBone::X] = local.at.x, v[SpineBone::Y] = local.at.y;
        const float along = math::length(local.x), up = math::length(local.y);
        v[SpineBone::ShearX] = 0.0f;
        v[SpineBone::Rotation] = angleOf(local.x);
        v[SpineBone::ScaleX] = along;
        const float leans = shortWay(angleOf(local.y) - angleOf(local.x)); // 90 when it's straight, -90 when it's mirrored
        v[SpineBone::ScaleY] = leans >= 0.0f ? up : -up;
        v[SpineBone::ShearY] = leans >= 0.0f ? leans - 90.0f : leans + 90.0f;
        m_inherit[bone] = Inherit::Normal;
        placeAll();
    }

    void follow(const C& c, std::span<const float> mix) {
        if (std::ranges::all_of(mix, [](float m) { return m == 0.0f; })) return;
        const auto target = static_cast<usize>(c.target);
        for (const i32 b : c.bones) {
            const auto bone = static_cast<usize>(b);
            if (c.local) { // its own values take on the target's
                auto& v = m_values[bone];
                const auto t = m_values[target];
                const auto take = [&](SpineBone::Value which, float add, float part, bool angle) {
                    float& now = v[which];
                    if (c.relative) now += (t[which] + add) * part;
                    else now += (angle ? shortWay(t[which] + add - now) : t[which] + add - now) * part;
                };
                const float wasX = v[SpineBone::ScaleX], wasY = v[SpineBone::ScaleY];
                take(SpineBone::Rotation, c.rotation, mix[C::MixRotate], true);
                take(SpineBone::X, c.x, mix[C::MixX], false);
                take(SpineBone::Y, c.y, mix[C::MixY], false);
                take(SpineBone::ScaleX, c.scaleX, mix[C::MixScaleX], false);
                take(SpineBone::ScaleY, c.scaleY, mix[C::MixScaleY], false);
                take(SpineBone::ShearY, c.shearY, mix[C::MixShearY], true);
                if (c.relative) { // sizes are times each other
                    v[SpineBone::ScaleX] = wasX * (1.0f + (t[SpineBone::ScaleX] - 1.0f + c.scaleX) * mix[C::MixScaleX]);
                    v[SpineBone::ScaleY] = wasY * (1.0f + (t[SpineBone::ScaleY] - 1.0f + c.scaleY) * mix[C::MixScaleY]);
                }
                placeAll();
                continue;
            }
            const Place2D& t = m_places[target];
            Place2D now = m_places[bone];
            const float mirrored = t.area() >= 0.0f ? 1.0f : -1.0f;
            if (mix[C::MixRotate] != 0.0f) {
                const float to = angleOf(t.x) + c.rotation * mirrored;
                now = turned(now, shortWay(c.relative ? to : to - angleOf(now.x)) * mix[C::MixRotate]);
            }
            const vec2 to = t.point({c.x, c.y});
            if (c.relative) now.at += vec2{to.x * mix[C::MixX], to.y * mix[C::MixY]};
            else now.at += vec2{(to.x - now.at.x) * mix[C::MixX], (to.y - now.at.y) * mix[C::MixY]};
            const auto sized = [&](vec2 mine, vec2 its, float add, float part) {
                const float has = math::length(mine), wants = math::length(its) + add;
                if (part == 0.0f || has < 1e-6f) return mine;
                return mine * (c.relative ? 1.0f + (wants - 1.0f) * part : (has + (wants - has) * part) / has);
            };
            now.x = sized(now.x, t.x, c.scaleX, mix[C::MixScaleX]);
            now.y = sized(now.y, t.y, c.scaleY, mix[C::MixScaleY]);
            if (mix[C::MixShearY] != 0.0f) {
                const float leans = shortWay(angleOf(t.y) - angleOf(t.x)) + c.shearY * mirrored, has = shortWay(angleOf(now.y) - angleOf(now.x));
                const float by = shortWay(c.relative ? leans - 90.0f : leans - has) * mix[C::MixShearY];
                now.y = way(angleOf(now.y) + by) * math::length(now.y);
            }
            setPlace(bone, now);
        }
    }

    // A path as short lines, with how far along it each point is.
    struct Track {
        std::vector<vec2> points;
        std::vector<float> far;
        bool closed = false;
        float whole() const { return far.back(); }
        vec2 at(float length, vec2* ahead) const {
            if (closed && whole() > 0.0f) length -= whole() * std::floor(length / whole());
            usize next = static_cast<usize>(std::upper_bound(far.begin(), far.end(), length) - far.begin());
            next = std::clamp<usize>(next, 1, far.size() - 1); // past its ends it goes on straight
            const vec2 a = points[next - 1], b = points[next];
            const float step = far[next] - far[next - 1];
            if (ahead) *ahead = b - a;
            return step > 1e-9f ? a + (b - a) * ((length - far[next - 1]) / step) : a;
        }
    };
    std::optional<Track> trackOf(i32 slot, const SpineAnimation* animation, float time) const {
        std::string shape = m_file.slots[static_cast<usize>(slot)].shape;
        if (animation)
            for (const auto& [of, keys] : animation->shapes)
                if (of == slot)
                    for (const auto& k : keys)
                        if (k.time <= time) shape = k.shape;
        const assets::SpinePath* path = nullptr;
        for (const assets::SpineSkin& s : m_file.skins)
            for (const assets::SpinePath& p : s.paths)
                if (p.slot == slot && p.name == shape && !path) path = &p;
        if (!path) return std::nullopt;
        std::vector<vec2> at;
        for (usize i = 0; i + 1 < path->firstPull.size(); ++i) {
            vec2 sum{};
            for (i32 k = path->firstPull[i]; k < path->firstPull[i + 1]; ++k) {
                const assets::SpinePull& p = path->pulls[static_cast<usize>(k)];
                sum += m_places[static_cast<usize>(p.bone)].point(p.at) * p.weight;
            }
            at.push_back(sum);
        }
        Track out;
        out.closed = path->closed;
        const usize corners = at.size() / 3;
        out.points.push_back(at[1]);
        out.far.push_back(0.0f);
        for (usize c = 0; c + (path->closed ? 0 : 1) < corners; ++c) {
            const vec2 a = at[c * 3 + 1], b = at[c * 3 + 2], d = at[(c + 1) % corners * 3], e = at[(c + 1) % corners * 3 + 1];
            constexpr int kSteps = 24;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / kSteps, r = 1.0f - t;
                const vec2 p = a * (r * r * r) + b * (3.0f * r * r * t) + d * (3.0f * r * t * t) + e * (t * t * t);
                out.far.push_back(out.far.back() + math::length(p - out.points.back()));
                out.points.push_back(p);
            }
        }
        if (out.points.size() < 2) return std::nullopt;
        return out;
    }

    // The bones stand along a path, one after another.
    void along(const C& c, std::span<const float> set, const SpineAnimation* animation, float time) {
        const float turnMix = set[C::AlongRotate], mixX = set[C::AlongX], mixY = set[C::AlongY];
        if (turnMix == 0.0f && mixX == 0.0f && mixY == 0.0f) return;
        const std::optional<Track> track = trackOf(c.target, animation, time);
        if (!track) return;
        const usize n = c.bones.size();
        const auto lengthOf = [&](usize i) { return m_file.bones[static_cast<usize>(c.bones[i])].length; };
        float shared = 0.0f;
        for (usize i = 0; i < n; ++i) shared += lengthOf(i);
        std::vector<vec2> spots, ahead;
        float at = set[C::Position] * (c.part ? track->whole() : 1.0f);
        for (usize i = 0; i <= n; ++i) {
            ahead.emplace_back();
            spots.push_back(track->at(at, &ahead.back()));
            if (i == n) break;
            const float size = math::length(m_places[static_cast<usize>(c.bones[i])].x);
            switch (c.space) {
            case C::Space::Length: at += (lengthOf(i) + set[C::Spacing]) * size; break;
            case C::Space::Fixed: at += set[C::Spacing] * size; break;
            case C::Space::Part: at += set[C::Spacing] * track->whole(); break;
            case C::Space::Shared: at += shared > 0.0f ? set[C::Spacing] * track->whole() * lengthOf(i) * static_cast<float>(n) / shared : 0.0f; break;
            }
        }
        const float mirrored = m_places[static_cast<usize>(m_file.slots[static_cast<usize>(c.target)].bone)].area() >= 0.0f ? 1.0f : -1.0f;
        std::vector<std::pair<usize, Place2D>> placed;
        for (usize i = 0; i < n; ++i) {
            const auto bone = static_cast<usize>(c.bones[i]);
            Place2D now = m_places[bone];
            now.at += vec2{(spots[i].x - now.at.x) * mixX, (spots[i].y - now.at.y) * mixY};
            const vec2 next = spots[i + 1] - spots[i];
            if (c.turn == C::Turn::ChainScale) {
                const float has = math::length(now.x) * lengthOf(i);
                if (has > 1e-4f) now.x *= 1.0f + (math::length(next) / has - 1.0f) * turnMix;
            }
            const vec2 to = c.turn == C::Turn::Tangent || math::length(next) < 1e-6f ? ahead[i] : next;
            if (turnMix != 0.0f && math::length(to) > 1e-9f) now = turned(now, shortWay(angleOf(to) + c.rotation * mirrored - angleOf(now.x)) * turnMix);
            placed.emplace_back(bone, now);
        }
        std::ranges::sort(placed, {}, &std::pair<usize, Place2D>::first); // those they hang from first, so that each stays
        for (const auto& [bone, place] : placed) setPlace(bone, place);
    }

    const SpineFile& m_file;
    std::vector<std::array<float, SpineBone::kValues>> m_values;
    std::vector<Inherit> m_inherit;
    std::vector<Place2D> m_places;
};

SpriteBone boneOf(const SpineBone& b, const Place2D& at, float unit) {
    const BonePlace2D p = at.parts();
    SpriteBone out;
    out.name = b.name;
    out.parent = b.parent;
    out.start = p.at * unit;
    out.angle = p.turn / kDegree;
    out.size = p.size;
    out.slant = p.slant;
    out.length = b.length * p.size.x * unit;
    return out;
}

// The four that pull a point the most, by their place in the shape's pulls.
std::vector<i32> strongest(const SpineShape& s, usize point) {
    std::vector<i32> all;
    for (i32 k = s.firstPull[point]; k < s.firstPull[point + 1]; ++k) all.push_back(k);
    std::ranges::stable_sort(all, [&](i32 a, i32 b) { return s.pulls[static_cast<usize>(a)].weight > s.pulls[static_cast<usize>(b)].weight; });
    if (all.size() > 4) all.resize(4);
    return all;
}

const std::string& outfitOf(const std::string& skin) {
    static const std::string always;
    return skin == "default" ? always : skin; // what's in the default skin shows whatever is worn
}

} // namespace

std::vector<Place2D> spinePose(const SpineFile& file, const SpineAnimation* animation, float seconds) { return Poser(file, animation, seconds).places(); }

SpriteSkin spineSkin(const SpineFile& file, const assets::SpineAtlas& atlas, float unit, std::vector<std::string>& warnings) {
    SpriteSkin skin;
    skin.unit = unit;
    const std::vector<Place2D> rest = spinePose(file, nullptr, 0.0f);
    std::vector<Place2D> hold;
    for (usize i = 0; i < rest.size(); ++i) {
        skin.bones.push_back(boneOf(file.bones[i], rest[i], unit));
        hold.push_back(boneHold(skin.bones.back()));
    }
    std::vector<bool> never(file.slots.size(), false); // on a bone that no skin has
    for (const SpineSlot& s : file.slots) {
        SpriteSlot slot{.name = s.name, .shape = s.shape, .outfits = {}, .color = s.color, .additive = s.additive};
        if (file.bones[static_cast<usize>(s.bone)].bySkin) {
            bool always = false;
            for (const assets::SpineSkin& k : file.skins)
                if (std::ranges::find(k.bones, s.bone) != k.bones.end()) {
                    if (outfitOf(k.name).empty()) always = true;
                    else slot.outfits += (slot.outfits.empty() ? "" : ",") + k.name;
                }
            if (always) slot.outfits.clear();
            else never[skin.slots.size()] = slot.outfits.empty();
        }
        skin.slots.push_back(std::move(slot));
    }
    std::set<std::string> missing;
    bool pages = false;
    for (const assets::SpineSkin& from : file.skins)
        for (const SpineShape& s : from.shapes) {
            if (never[static_cast<usize>(s.slot)]) continue;
            const assets::SpineAtlas::Region* region = atlas.find(s.region);
            if (!region || region->page != 0) {
                if (region) pages = true;
                else missing.insert(s.region);
                continue;
            }
            const vec2 page = atlas.pages[0].size;
            const auto first = static_cast<i32>(skin.points.size());
            SpritePart part{.slot = s.slot, .shape = s.name, .outfit = outfitOf(from.name), .color = s.color, .firstPoint = first,
                            .firstTriangle = static_cast<i32>(skin.triangles.size())};
            const auto point = [&](vec2 uv) {
                const vec2 at = region->place(uv);
                skin.uvs.push_back({at.x / page.x, at.y / page.y});
            };
            const auto pull = [&](usize k, i32 bone, vec2 at, float weight, vec2& sum) {
                const auto b = static_cast<usize>(bone);
                skin.influences[skin.influences.size() - 4 + k] = static_cast<u8>(bone);
                skin.weights[skin.weights.size() - 4 + k] = weight;
                skin.holds[skin.holds.size() - 4 + k] = hold[b].point(at * unit);
                sum += rest[b].point(at) * (weight * unit);
            };
            const auto begin = [&] {
                skin.influences.resize(skin.influences.size() + 4, 0);
                skin.weights.resize(skin.weights.size() + 4, 0.0f);
                skin.holds.resize(skin.holds.size() + 4, {});
            };
            if (!s.mesh) { // its picture's corners, less what was cut off
                const vec2 low{region->cut.x / region->whole.x, region->cut.y / region->whole.y};
                const vec2 high = low + vec2{region->size.x / region->whole.x, region->size.y / region->whole.y};
                const i32 bone = file.slots[static_cast<usize>(s.slot)].bone;
                for (const vec2 q : {vec2{low.x, low.y}, vec2{high.x, low.y}, vec2{high.x, high.y}, vec2{low.x, high.y}}) {
                    const vec2 flat{(q.x - 0.5f) * s.size.x * s.scale.x, (q.y - 0.5f) * s.size.y * s.scale.y};
                    begin();
                    vec2 sum{};
                    pull(0, bone, s.position + way(s.rotation) * flat.x + way(s.rotation + 90.0f) * flat.y, 1.0f, sum);
                    skin.points.push_back(sum);
                    point({q.x, 1.0f - q.y});
                }
                for (const i32 t : {0, 1, 2, 0, 2, 3}) skin.triangles.push_back(first + t);
            } else {
                for (usize i = 0; i < s.uvs.size(); ++i) {
                    begin();
                    const std::vector<i32> by = strongest(s, i);
                    float total = 0.0f;
                    for (const i32 k : by) total += s.pulls[static_cast<usize>(k)].weight;
                    vec2 sum{};
                    for (usize k = 0; k < by.size(); ++k) {
                        const assets::SpinePull& p = s.pulls[static_cast<usize>(by[k])];
                        pull(k, p.bone, p.at, total > 0.0f ? p.weight / total : 0.0f, sum);
                    }
                    skin.points.push_back(sum);
                    point(s.uvs[i]);
                }
                for (const i32 t : s.triangles) skin.triangles.push_back(first + t);
            }
            part.points = static_cast<i32>(skin.points.size()) - first;
            part.triangles = static_cast<i32>(skin.triangles.size()) - part.firstTriangle;
            skin.parts.push_back(std::move(part));
        }
    skin.painted = true; // its weights are the file's
    if (!missing.empty()) {
        std::string list;
        for (const std::string& m : missing) list += (list.empty() ? "" : ", ") + m;
        warnings.push_back("pictures that aren't in its atlas: " + list);
    }
    if (pages) warnings.push_back(std::format("only its atlas's first picture, {}, is used: in Spine, pack it into one page", atlas.pages[0].image));
    if (atlas.pages[0].premultiplied) warnings.push_back("its atlas has premultiplied colors, which makes dark edges: in Spine, turn off Premultiply alpha in the texture packer's settings");
    return skin;
}

std::optional<AnimationClip2D> spineClip(const SpineFile& file, std::string_view name) {
    const auto it = std::ranges::find(file.animations, name, &SpineAnimation::name);
    if (it == file.animations.end()) return std::nullopt;
    const SpineAnimation& a = *it;
    auto made = std::make_shared<SkinClip2D>();
    const usize n = file.bones.size();
    // Sixty a second, so that the last is at its end; an hour of it isn't sixty times as many.
    const float seconds = std::min(a.seconds, 600.0f);
    made->frames = std::max(1, static_cast<i32>(std::ceil(seconds * 60.0f - 1e-3f)) + 1);
    made->rate = seconds > 0.0f ? static_cast<float>(made->frames - 1) / seconds : 60.0f;
    for (const SpineBone& b : file.bones) made->bones.push_back(b.name);
    made->places.reserve(n * static_cast<usize>(made->frames));
    for (i32 f = 0; f < made->frames; ++f) {
        const std::vector<Place2D> places = spinePose(file, &a, static_cast<float>(f) / made->rate);
        for (usize i = 0; i < n; ++i) {
            const i32 p = file.bones[i].parent;
            BonePlace2D local = (p >= 0 ? places[static_cast<usize>(p)].inverse() * places[i] : places[i]).parts();
            if (f > 0) { // on from the frame before, not the other way round
                const float before = made->places[made->places.size() - n].turn;
                local.turn = before + shortWay((local.turn - before) / kDegree) * kDegree;
            }
            made->places.push_back(local);
        }
    }
    for (const auto& [slot, keys] : a.shapes) {
        std::vector<SkinClip2D::Shape> out;
        for (const auto& k : keys) out.push_back({k.time, k.shape});
        made->shapes.emplace_back(file.slots[static_cast<usize>(slot)].name, std::move(out));
    }
    for (usize s = 0; s < file.slots.size(); ++s) {
        std::vector<vec4> colors;
        for (const SpineAnimation::Track& t : a.colors) {
            if (static_cast<usize>(t.of) != s) continue;
            if (colors.empty()) colors.assign(static_cast<usize>(made->frames), file.slots[s].color);
            for (usize f = 0; f < colors.size(); ++f) {
                float& v = colors[f][t.value];
                v = std::clamp(t.channel.at(static_cast<float>(f) / made->rate, v), 0.0f, 1.0f);
            }
        }
        if (!colors.empty()) made->colors.emplace_back(file.slots[s].name, std::move(colors));
    }
    for (const auto& o : a.orders) made->orders.push_back({o.time, o.slots});
    const std::vector<Place2D> rest = spinePose(file, nullptr, 0.0f);
    for (const SpineAnimation::Bend& bend : a.bends)
        for (const assets::SpineSkin& skin : file.skins)
            for (const SpineShape& s : skin.shapes) {
                if (!s.mesh || s.slot != bend.slot || s.bendsSkin != bend.skin || s.bendsAs != bend.shape || bend.keys.empty() || s.pulls.size() * 2 != bend.keys[0].size()) continue;
                SkinClip2D::Bend out{.slot = file.slots[static_cast<usize>(s.slot)].name, .outfit = outfitOf(skin.name), .shape = s.name, .times = {}, .moves = {}};
                const auto add = [&](float time) {
                    const float at = std::clamp(bend.along.at(time, 0.0f), 0.0f, static_cast<float>(bend.keys.size() - 1));
                    const auto from = static_cast<usize>(at), to = std::min(from + 1, bend.keys.size() - 1);
                    std::vector<vec2> moves(s.uvs.size() * 4);
                    for (usize i = 0; i < s.uvs.size(); ++i) {
                        const std::vector<i32> by = strongest(s, i);
                        for (usize k = 0; k < by.size(); ++k) {
                            const auto p = static_cast<usize>(by[k]);
                            const auto value = [&](usize which) { return bend.keys[from][which] + (bend.keys[to][which] - bend.keys[from][which]) * (at - static_cast<float>(from)); };
                            const BonePlace2D held = rest[static_cast<usize>(s.pulls[p].bone)].parts();
                            const float turn = held.turn / kDegree;
                            moves[i * 4 + k] = way(turn) * value(p * 2) + way(turn + 90.0f) * value(p * 2 + 1); // as the bone lies
                        }
                    }
                    out.times.push_back(time);
                    out.moves.push_back(std::move(moves));
                };
                using Next = assets::SpineChannel::Key::Next;
                const auto& keys = bend.along.keys;
                for (usize k = 0; k < keys.size(); ++k) {
                    add(keys[k].time);
                    if (k + 1 == keys.size()) break;
                    if (keys[k].next == Next::Held) add(std::max(keys[k].time, keys[k + 1].time - 1e-3f));
                    if (keys[k].next == Next::Curved)
                        for (float t = keys[k].time + 1.0f / 30.0f; t < keys[k + 1].time - 1e-3f && t < seconds; t += 1.0f / 30.0f) add(t);
                }
                made->bends.push_back(std::move(out));
            }
    AnimationClip2D clip;
    clip.pictures = false;
    clip.fps = 60.0f;
    clip.seconds = std::max(seconds, 1.0f / 60.0f);
    for (const auto& e : a.events) clip.events.push_back({std::min(static_cast<i32>(std::lround(e.time * clip.fps)), static_cast<i32>(clip.steps()) - 1), e.name});
    clip.skin = std::move(made);
    return clip;
}

AnimatorController2D spineAnimator(const SpineFile& file, std::string_view path) {
    AnimatorController2D out;
    for (const SpineAnimation& a : file.animations) {
        AnimatorController2D::State s;
        s.name = a.name;
        s.clip = std::format("{}#{}", path, a.name);
        if (out.start.empty() || a.name == "idle" || (a.name == "Idle" && out.start != "idle")) out.start = a.name;
        out.states.push_back(std::move(s));
    }
    return out;
}

std::optional<Scene> importSpine(const std::filesystem::path& file, std::string* error, const assets::AssetDatabase* assets, std::vector<std::string>& warnings) {
    const auto fail = [&](std::string why) {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    const std::optional<std::string> text = readTextFile(file);
    if (!text) return fail("can't open " + file.string());
    std::string why;
    const std::optional<SpineFile> read = assets::readSpineFile(*text, &why);
    if (!read) return fail(file.filename().string() + ": " + why);
    warnings.insert(warnings.end(), read->warnings.begin(), read->warnings.end());
    // Its atlas: by the same name, or without Spine's own endings (hero-pro.json, hero.atlas), or the only one in its folder.
    const std::filesystem::path folder = file.parent_path();
    std::string stem = file.stem().string();
    std::vector<std::string> names{stem + ".atlas", stem + ".atlas.txt"};
    for (const std::string_view ending : {"-pro", "-ess"})
        if (stem.ends_with(ending)) names.push_back(stem.substr(0, stem.size() - ending.size()) + ".atlas");
    std::optional<std::string> packed;
    std::string from;
    for (const std::string& name : names)
        if (!packed && (packed = readTextFile(folder / name))) from = name;
    if (assets && !assets->isOpen()) assets = nullptr;
    std::error_code ec; // (a folder can be reached by two paths, through a link)
    const std::string relative = assets ? std::filesystem::relative(file, assets->root(), ec).generic_string() : std::string();
    const std::string prefix = relative.find('/') == std::string::npos ? std::string() : relative.substr(0, relative.find_last_of('/') + 1);
    if (!packed && assets) {
        const assets::AssetInfo* only = nullptr;
        int found = 0;
        for (const assets::AssetInfo* a : assets->all())
            if (a->extension == "atlas" && a->path.starts_with(prefix) && a->path.find('/', prefix.size()) == std::string::npos) only = a, ++found;
        if (found == 1 && (packed = readTextFile(assets->absolutePath(only->path)))) from = only->path.substr(prefix.size());
    }
    if (!packed) return fail(std::format("{}: its atlas isn't next to it: {}", file.filename().string(), names[0]));
    const std::optional<assets::SpineAtlas> atlas = assets::readSpineAtlas(*packed, &why);
    if (!atlas) return fail(from + ": " + why);

    const assets::AssetInfo* info = assets ? assets->find(relative) : nullptr;
    const float pixels = info ? assets::SpineImport::from(info->settings).pixelsPerUnit : assets::SpineImport{}.pixelsPerUnit;
    Scene scene(file.stem().string());
    const EntityId e = scene.create(file.stem().string(), kNoEntity, Guid{0x5370696e65ull, 1});
    SpriteRenderer sprite;
    sprite.texture = prefix + atlas->pages[0].image;
    sprite.pixelsPerUnit = pixels;
    if (assets && !assets->find(sprite.texture)) warnings.push_back(std::format("its picture {} isn't in the project", sprite.texture));
    scene.set(e, std::move(sprite));
    scene.set(e, spineSkin(*read, *atlas, 1.0f / pixels, warnings));
    if (!read->animations.empty()) {
        Animator2D animator;
        animator.animator = relative;
        scene.set(e, std::move(animator));
    }
    return scene;
}

} // namespace ayana::scene
