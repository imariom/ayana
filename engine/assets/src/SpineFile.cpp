#include "ayana/assets/SpineFile.h"

#include "TextValue.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

namespace ayana::assets {
namespace {

using namespace text;
using math::vec2;
using math::vec4;

vec4 colorOf(const std::string& hex, vec4 otherwise = {1, 1, 1, 1}) { // rrggbbaa, or rrggbb
    vec4 c = otherwise;
    for (usize i = 0; i < 4 && i * 2 + 2 <= hex.size(); ++i) {
        u32 v = 0;
        const char* at = hex.data() + i * 2;
        if (std::from_chars(at, at + 2, v, 16).ptr != at + 2) return otherwise;
        c[static_cast<int>(i)] = static_cast<float>(v) / 255.0f;
    }
    return c;
}

class Reader {
public:
    explicit Reader(const Value& v) : m_v(v) {}

    SpineFile read() {
        const Value& skeleton = m_v["skeleton"];
        m_file.version = skeleton["spine"].str();
        if (skeleton.null() || m_v["bones"].list().empty()) throw Broken("it has no skeleton: is it Spine's JSON export?");
        m_old = std::atoi(m_file.version.c_str()) < 4; // how curves are written
        for (const Value& b : m_v["bones"].list()) bone(b);
        for (const Value& s : m_v["slots"].list()) slot(s);
        for (const Value& k : m_v["ik"].list()) reach(k);
        for (const Value& k : m_v["transform"].list()) follow(k);
        for (const Value& k : m_v["path"].list()) along(k);
        std::ranges::stable_sort(m_file.constraints, {}, &SpineConstraint::order);
        if (!m_v["physics"].list().empty()) warn("physics constraints");
        skins();
        const Value& all = m_v["animations"];
        if (all.kind == Value::Kind::Object)
            for (usize i = 0; i < all.keys.size(); ++i) animation(all.keys[i], all.items[i]);
        if (!m_missing.empty()) {
            std::string list;
            for (const std::string& what : m_missing) list += (list.empty() ? "" : ", ") + what;
            m_file.warnings.push_back("left out, as Ayana doesn't have them: " + list);
        }
        return std::move(m_file);
    }

private:
    void warn(std::string what) { m_missing.insert(std::move(what)); }
    template <typename T> static i32 named(const std::vector<T>& in, const std::string& name) {
        for (usize i = 0; i < in.size(); ++i)
            if (in[i].name == name) return static_cast<i32>(i);
        return -1;
    }
    i32 boneNamed(const Value& v, std::string_view who) const {
        const i32 at = named(m_file.bones, v.str());
        if (at < 0) throw Broken(std::format("{} is on a bone that isn't there: '{}'", who, v.str()));
        return at;
    }

    void bone(const Value& v) {
        using V = SpineBone::Value;
        SpineBone b;
        b.name = v["name"].str();
        if (m_file.bones.size() >= 256) throw Broken("it has more than 256 bones");
        if (!m_file.bones.empty()) b.parent = boneNamed(v["parent"], "bone '" + b.name + "'");
        b.length = v["length"].real();
        static constexpr const char* names[V::kValues] = {"x", "y", "rotation", "scaleX", "scaleY", "shearX", "shearY"};
        for (usize i = 0; i < V::kValues; ++i) b.setup[i] = v[names[i]].real(b.setup[i]);
        const std::string how = !v["inherit"].null() ? v["inherit"].str() : v["transform"].str(); // 4.2, and before
        using Inherit = SpineBone::Inherit;
        if (how == "onlyTranslation") b.inherit = Inherit::OnlyTranslation;
        else if (how == "noRotationOrReflection") b.inherit = Inherit::NoRotationOrReflection;
        else if (how == "noScale") b.inherit = Inherit::NoScale;
        else if (how == "noScaleOrReflection") b.inherit = Inherit::NoScaleOrReflection;
        b.bySkin = v["skin"].flag();
        m_file.bones.push_back(std::move(b));
    }

    void slot(const Value& v) {
        SpineSlot s;
        s.name = v["name"].str();
        s.bone = boneNamed(v["bone"], "slot '" + s.name + "'");
        s.color = colorOf(v["color"].str());
        s.shape = v["attachment"].str();
        const std::string blend = v["blend"].str();
        s.additive = blend == "additive";
        if (blend == "multiply" || blend == "screen") warn(std::format("the blend mode '{}'", blend));
        if (!v["dark"].null()) warn("a second color of a slot");
        m_file.slots.push_back(std::move(s));
    }

    SpineConstraint constraint(const Value& v, SpineConstraint::Kind kind) {
        SpineConstraint c;
        c.kind = kind;
        c.name = v["name"].str();
        c.order = v["order"].integer();
        for (const Value& b : v["bones"].list()) c.bones.push_back(boneNamed(b, "constraint '" + c.name + "'"));
        if (kind != SpineConstraint::Kind::Along) c.target = boneNamed(v["target"], "constraint '" + c.name + "'");
        return c;
    }

    void reach(const Value& v) {
        using C = SpineConstraint;
        C c = constraint(v, C::Kind::Reach);
        c.setup[C::Mix] = v["mix"].real(1.0);
        c.setup[C::Softness] = v["softness"].real();
        c.setup[C::Bend] = v["bendPositive"].flag(true) ? 1.0f : 0.0f;
        c.setup[C::Compress] = v["compress"].flag() ? 1.0f : 0.0f;
        c.setup[C::Stretch] = v["stretch"].flag() ? 1.0f : 0.0f;
        c.uniform = v["uniform"].flag();
        if (!c.bones.empty()) m_file.constraints.push_back(std::move(c));
    }

    // How much a transform constraint does, in the words of 4.x or those before.
    static void mixes(const Value& v, float* to) {
        using C = SpineConstraint;
        const auto one = [&](std::string_view now, std::string_view before, double otherwise) { return !v[now].null() ? v[now].real() : v[before].real(otherwise); };
        to[C::MixRotate] = one("mixRotate", "rotateMix", 1.0);
        to[C::MixX] = one("mixX", "translateMix", 1.0);
        to[C::MixY] = v["mixY"].real(static_cast<double>(to[C::MixX]));
        to[C::MixScaleX] = one("mixScaleX", "scaleMix", 1.0);
        to[C::MixScaleY] = v["mixScaleY"].real(static_cast<double>(to[C::MixScaleX]));
        to[C::MixShearY] = one("mixShearY", "shearMix", 1.0);
    }

    void follow(const Value& v) {
        using C = SpineConstraint;
        C c = constraint(v, C::Kind::Follow);
        mixes(v, c.setup);
        c.rotation = v["rotation"].real(), c.x = v["x"].real(), c.y = v["y"].real();
        c.scaleX = v["scaleX"].real(), c.scaleY = v["scaleY"].real(), c.shearY = v["shearY"].real();
        c.local = v["local"].flag(), c.relative = v["relative"].flag();
        m_file.constraints.push_back(std::move(c));
    }

    static void alongMixes(const Value& v, float* to) {
        using C = SpineConstraint;
        to[C::AlongRotate] = !v["mixRotate"].null() ? v["mixRotate"].real() : v["rotateMix"].real(1.0);
        to[C::AlongX] = !v["mixX"].null() ? v["mixX"].real() : v["translateMix"].real(1.0);
        to[C::AlongY] = v["mixY"].real(static_cast<double>(to[C::AlongX]));
    }

    void along(const Value& v) {
        using C = SpineConstraint;
        C c = constraint(v, C::Kind::Along);
        c.target = named(m_file.slots, v["target"].str());
        if (c.target < 0) throw Broken(std::format("constraint '{}' is on a slot that isn't there: '{}'", c.name, v["target"].str()));
        c.setup[C::Position] = v["position"].real();
        c.setup[C::Spacing] = v["spacing"].real();
        alongMixes(v, c.setup);
        c.rotation = v["rotation"].real();
        c.part = v["positionMode"].str() != "fixed";
        const std::string space = v["spacingMode"].str(), turn = v["rotateMode"].str();
        c.space = space == "fixed" ? C::Space::Fixed : space == "percent" ? C::Space::Part : space == "proportional" ? C::Space::Shared : C::Space::Length;
        c.turn = turn == "chain" ? C::Turn::Chain : turn == "chainScale" ? C::Turn::ChainScale : C::Turn::Tangent;
        m_file.constraints.push_back(std::move(c));
    }

    // --- Skins ---

    struct Link {
        usize skin, shape;
        std::string fromSkin, from;
        bool bends;
    };

    void skins() {
        const Value& all = m_v["skins"];
        std::vector<Link> links;
        const auto add = [&](const std::string& name, const Value& slots, const Value& bones) {
            SpineSkin skin;
            skin.name = name;
            for (const Value& b : bones.list())
                for (i32 at = named(m_file.bones, b.str()); at >= 0; at = m_file.bones[static_cast<usize>(at)].parent)
                    if (std::ranges::find(skin.bones, at) == skin.bones.end()) skin.bones.push_back(at);
            for (usize i = 0; i < slots.keys.size(); ++i) {
                const i32 slot = named(m_file.slots, slots.keys[i]);
                if (slot < 0) throw Broken(std::format("skin '{}' is on a slot that isn't there: '{}'", name, slots.keys[i]));
                for (usize k = 0; k < slots.items[i].keys.size(); ++k) shape(skin, m_file.skins.size(), slot, slots.items[i].keys[k], slots.items[i].items[k], links);
            }
            m_file.skins.push_back(std::move(skin));
        };
        for (const Value& s : all.list()) add(s["name"].str(), s["attachments"], s["bones"]);
        if (all.kind == Value::Kind::Object) // before 3.8
            for (usize i = 0; i < all.keys.size(); ++i) add(all.keys[i], all.items[i], Value{});
        for (const Link& l : links) { // meshes that share another's points
            SpineShape& to = m_file.skins[l.skin].shapes[l.shape];
            const SpineShape* from = nullptr;
            for (const SpineSkin& s : m_file.skins)
                if (s.name == l.fromSkin)
                    for (const SpineShape& h : s.shapes)
                        if (h.slot == to.slot && h.name == l.from && h.mesh && &h != &to) from = &h;
            if (!from || from->uvs.empty()) {
                m_file.warnings.push_back(std::format("the mesh '{}' shares the points of one that isn't there: '{}'", to.name, l.from));
                continue;
            }
            to.uvs = from->uvs;
            to.triangles = from->triangles;
            to.pulls = from->pulls;
            to.firstPull = from->firstPull;
            to.bendsSkin = l.bends ? l.fromSkin : std::string();
            to.bendsAs = l.bends ? l.from : std::string();
        }
    }

    void shape(SpineSkin& skin, usize skinAt, i32 slot, const std::string& key, const Value& v, std::vector<Link>& links) {
        const std::string type = v["type"].str();
        if (type == "clipping") return warn("clipping");
        if (type == "boundingbox" || type == "point") return; // not drawn
        if (type == "path") {
            SpinePath p;
            p.slot = slot;
            p.name = key;
            p.closed = v["closed"].flag();
            const i32 count = v["vertexCount"].integer();
            if (count < 6 || count % 3 != 0 || count > 1 << 16) throw Broken(std::format("the path '{}' is damaged", key));
            pulls(v["vertices"].list(), static_cast<usize>(count), slot, key, p.pulls, p.firstPull);
            skin.paths.push_back(std::move(p));
            return;
        }
        SpineShape s;
        s.slot = slot;
        s.name = key;
        s.region = !v["path"].null() ? v["path"].str() : !v["name"].null() ? v["name"].str() : key;
        s.color = colorOf(v["color"].str());
        s.bendsSkin = skin.name;
        s.bendsAs = key;
        if (const Value& q = v["sequence"]; !q.null()) { // its first picture
            warn("sequences of pictures");
            s.region += std::format("{:0{}}", q["start"].integer(1) + q["setup"].integer(), std::clamp(q["digits"].integer(), 0, 9));
        }
        if (type.empty() || type == "region") {
            s.position = {v["x"].real(), v["y"].real()};
            s.scale = {v["scaleX"].real(1.0), v["scaleY"].real(1.0)};
            s.rotation = v["rotation"].real();
            s.size = {v["width"].real(32.0), v["height"].real(32.0)};
        } else if (type == "mesh" || type == "skinnedmesh" || type == "weightedmesh" || type == "linkedmesh") {
            s.mesh = true;
            if (const Value& parent = v["parent"]; !parent.null()) {
                links.push_back({skinAt, skin.shapes.size(), v["skin"].null() ? "default" : v["skin"].str(), parent.str(), v["deform"].flag(v["timelines"].flag(true))});
            } else {
                points(s, v);
            }
        } else {
            return warn(std::format("attachments of the type '{}'", type));
        }
        skin.shapes.push_back(std::move(s));
    }

    void points(SpineShape& s, const Value& v) {
        const auto& uvs = v["uvs"].list();
        const usize n = uvs.size() / 2;
        for (usize i = 0; i < n; ++i) s.uvs.push_back({uvs[i * 2].real(), uvs[i * 2 + 1].real()});
        for (const Value& t : v["triangles"].list()) s.triangles.push_back(t.integer(-1));
        if (s.triangles.size() % 3 != 0 || std::ranges::any_of(s.triangles, [&](i32 t) { return t < 0 || static_cast<usize>(t) >= n; }))
            throw Broken(std::format("the mesh '{}' is damaged", s.name));
        pulls(v["vertices"].list(), n, s.slot, s.name, s.pulls, s.firstPull);
    }

    // Where `n` points are: each a pair on the slot's bone, or the count of its bones and four numbers for each.
    void pulls(const std::vector<Value>& at, usize n, i32 slot, const std::string& of, std::vector<SpinePull>& out, std::vector<i32>& first) const {
        const auto wrong = [&] { return Broken(std::format("the points of '{}' are damaged", of)); };
        first.push_back(0);
        if (at.size() == n * 2) {
            for (usize i = 0; i < n; ++i) {
                out.push_back({m_file.slots[static_cast<usize>(slot)].bone, {at[i * 2].real(), at[i * 2 + 1].real()}, 1.0f});
                first.push_back(static_cast<i32>(out.size()));
            }
            return;
        }
        usize k = 0;
        for (usize i = 0; i < n; ++i) {
            const i32 count = k < at.size() ? at[k++].integer() : -1;
            if (count < 0 || k + static_cast<usize>(count) * 4 > at.size()) throw wrong();
            for (i32 b = 0; b < count; ++b, k += 4) {
                const i32 bone = at[k].integer(-1);
                if (bone < 0 || static_cast<usize>(bone) >= m_file.bones.size()) throw wrong();
                out.push_back({bone, {at[k + 1].real(), at[k + 2].real()}, at[k + 3].real()});
            }
            first.push_back(static_cast<i32>(out.size()));
        }
    }

    // --- Animations ---

    // The number `value(key)` over time. `place`: which of a key's curves is its (4.x has one for each number).
    template <typename F> SpineChannel channel(const std::vector<Value>& keys, usize place, F value) const {
        using Next = SpineChannel::Key::Next;
        SpineChannel c;
        for (const Value& k : keys) {
            SpineChannel::Key key;
            key.time = std::max(k["time"].real(), c.keys.empty() ? 0.0f : c.keys.back().time);
            key.value = value(k);
            const Value& curve = k["curve"];
            const auto number = [&](usize i) { return i < curve.list().size() ? curve.list()[i].real() : 0.0f; };
            if (curve.kind == Value::Kind::Text) {
                key.next = Next::Held;
            } else if (m_old && !curve.null()) { // parts of the way to the next key: worked out below
                key.next = Next::Curved;
                key.curve = curve.kind == Value::Kind::List ? vec4{number(0), number(1), number(2), number(3)}
                                                            : vec4{curve.real(), k["c2"].real(0.0), k["c3"].real(1.0), k["c4"].real(1.0)};
            } else if (curve.list().size() >= (place + 1) * 4) {
                key.next = Next::Curved;
                key.curve = {number(place * 4), number(place * 4 + 1), number(place * 4 + 2), number(place * 4 + 3)};
            }
            c.keys.push_back(key);
        }
        if (m_old)
            for (usize i = 0; i + 1 < c.keys.size(); ++i) {
                SpineChannel::Key& a = c.keys[i];
                const float dt = c.keys[i + 1].time - a.time, dv = c.keys[i + 1].value - a.value;
                a.curve = {a.time + a.curve.x * dt, a.value + a.curve.y * dv, a.time + a.curve.z * dt, a.value + a.curve.w * dv};
            }
        return c;
    }

    static float lastOf(const std::vector<Value>& keys) { return keys.empty() ? 0.0f : std::max(keys.back()["time"].real(), 0.0f); }

    void animation(const std::string& name, const Value& v) {
        m_now = {};
        m_now.name = name;
        each(v["bones"], [&](const std::string& who, const Value& lines) {
            const i32 bone = named(m_file.bones, who);
            if (bone >= 0) each(lines, [&](const std::string& what, const Value& keys) { boneKeys(bone, what, keys.list()); });
        });
        each(v["slots"], [&](const std::string& who, const Value& lines) {
            const i32 slot = named(m_file.slots, who);
            if (slot >= 0) each(lines, [&](const std::string& what, const Value& keys) { slotKeys(slot, what, keys.list()); });
        });
        each(v["ik"], [&](const std::string& who, const Value& keys) { constraintKeys(SpineConstraint::Kind::Reach, who, keys.list()); });
        each(v["transform"], [&](const std::string& who, const Value& keys) { constraintKeys(SpineConstraint::Kind::Follow, who, keys.list()); });
        each(v["path"], [&](const std::string& who, const Value& lines) {
            each(lines, [&](const std::string& what, const Value& keys) { alongKeys(who, what, keys.list()); });
        });
        const bool older = v["attachments"].null();
        each(older ? v["deform"] : v["attachments"], [&](const std::string& skin, const Value& slots) {
            each(slots, [&](const std::string& who, const Value& shapes) {
                const i32 slot = named(m_file.slots, who);
                if (slot >= 0) each(shapes, [&](const std::string& shape, const Value& keys) { bendKeys(skin, slot, shape, older ? keys.list() : keys["deform"].list()); });
            });
        });
        orderKeys(!v["drawOrder"].null() ? v["drawOrder"].list() : v["draworder"].list());
        for (const Value& e : v["events"].list()) {
            m_now.events.push_back({std::max(e["time"].real(), 0.0f), e["name"].str()});
            m_now.seconds = std::max(m_now.seconds, m_now.events.back().time);
        }
        m_file.animations.push_back(std::move(m_now));
    }

    template <typename F> static void each(const Value& v, F f) {
        if (v.kind == Value::Kind::Object)
            for (usize i = 0; i < v.keys.size(); ++i) f(v.keys[i], v.items[i]);
    }

    void boneKeys(i32 bone, const std::string& what, const std::vector<Value>& keys) {
        using B = SpineBone;
        if (keys.empty()) return;
        m_now.seconds = std::max(m_now.seconds, lastOf(keys));
        const auto track = [&](B::Value to, usize place, std::string_view field, double otherwise) {
            m_now.bones.push_back({bone, static_cast<u8>(to), channel(keys, place, [&](const Value& k) { return k[field].real(otherwise); })});
        };
        if (what == "rotate") {
            m_now.bones.push_back({bone, B::Rotation, channel(keys, 0, [](const Value& k) { return !k["value"].null() ? k["value"].real() : k["angle"].real(); })});
            if (m_old) // each turn was taken the short way round
                for (usize i = 1; i < m_now.bones.back().channel.keys.size(); ++i) {
                    auto& all = m_now.bones.back().channel.keys;
                    const float whole = 360.0f * std::round((all[i - 1].value - all[i].value) / 360.0f);
                    all[i].value += whole;
                    all[i].curve.y += whole, all[i].curve.w += whole;
                    SpineChannel::Key& a = all[i - 1]; // its curve was made with the long way
                    const Value& c = keys[i - 1]["curve"];
                    if (a.next == SpineChannel::Key::Next::Curved && c.kind != Value::Kind::Text) {
                        const float dv = all[i].value - a.value;
                        const float y1 = c.kind == Value::Kind::List && c.list().size() > 3 ? c.list()[1].real() : keys[i - 1]["c2"].real(0.0);
                        const float y2 = c.kind == Value::Kind::List && c.list().size() > 3 ? c.list()[3].real() : keys[i - 1]["c4"].real(1.0);
                        a.curve.y = a.value + y1 * dv, a.curve.w = a.value + y2 * dv;
                    }
                }
        } else if (what == "translate") track(B::X, 0, "x", 0.0), track(B::Y, 1, "y", 0.0);
        else if (what == "translatex") track(B::X, 0, "value", 0.0);
        else if (what == "translatey") track(B::Y, 0, "value", 0.0);
        else if (what == "scale") track(B::ScaleX, 0, "x", 1.0), track(B::ScaleY, 1, "y", 1.0);
        else if (what == "scalex") track(B::ScaleX, 0, "value", 1.0);
        else if (what == "scaley") track(B::ScaleY, 0, "value", 1.0);
        else if (what == "shear") track(B::ShearX, 0, "x", 0.0), track(B::ShearY, 1, "y", 0.0);
        else if (what == "shearx") track(B::ShearX, 0, "value", 0.0);
        else if (what == "sheary") track(B::ShearY, 0, "value", 0.0);
        else warn(std::format("bone keys of the kind '{}'", what));
    }

    void slotKeys(i32 slot, const std::string& what, const std::vector<Value>& keys) {
        if (keys.empty()) return;
        m_now.seconds = std::max(m_now.seconds, lastOf(keys));
        if (what == "attachment") {
            std::vector<SpineAnimation::Shown> shown;
            for (const Value& k : keys) shown.push_back({std::max(k["time"].real(), shown.empty() ? 0.0f : shown.back().time), k["name"].str()});
            m_now.shapes.emplace_back(slot, std::move(shown));
            return;
        }
        const bool light = what == "rgba2" || what == "rgb2" || what == "twoColor";
        if (light) warn("a second color of a slot");
        if (what == "alpha") {
            m_now.colors.push_back({slot, 3, channel(keys, 0, [](const Value& k) { return k["value"].real(1.0); })});
        } else if (light || what == "rgba" || what == "rgb" || what == "color") {
            const u8 count = what == "rgb" || what == "rgb2" ? 3 : 4;
            for (u8 i = 0; i < count; ++i)
                m_now.colors.push_back({slot, i, channel(keys, i, [&](const Value& k) { return colorOf(k[light ? "light" : "color"].str())[i]; })});
        } else {
            warn(std::format("slot keys of the kind '{}'", what));
        }
    }

    void constraintKeys(SpineConstraint::Kind kind, const std::string& who, const std::vector<Value>& keys) {
        using C = SpineConstraint;
        i32 at = -1;
        for (usize i = 0; i < m_file.constraints.size(); ++i)
            if (m_file.constraints[i].kind == kind && m_file.constraints[i].name == who) at = static_cast<i32>(i);
        if (at < 0 || keys.empty()) return;
        m_now.seconds = std::max(m_now.seconds, lastOf(keys));
        if (kind == C::Kind::Reach) {
            m_now.constraints.push_back({at, C::Mix, channel(keys, 0, [](const Value& k) { return k["mix"].real(1.0); })});
            m_now.constraints.push_back({at, C::Softness, channel(keys, 1, [](const Value& k) { return k["softness"].real(); })});
            const auto flag = [&](C::ReachValue to, std::string_view field, bool otherwise) {
                SpineChannel c = channel(keys, 0, [&](const Value& k) { return k[field].flag(otherwise) ? 1.0f : 0.0f; });
                for (auto& k : c.keys) k.next = SpineChannel::Key::Next::Held;
                m_now.constraints.push_back({at, to, std::move(c)});
            };
            flag(C::Bend, "bendPositive", true);
            flag(C::Compress, "compress", false);
            flag(C::Stretch, "stretch", false);
            return;
        }
        for (u8 i = 0; i < C::kFollowValues; ++i)
            m_now.constraints.push_back({at, i, channel(keys, i, [&](const Value& k) {
                                             float all[C::kFollowValues];
                                             mixes(k, all);
                                             return all[i];
                                         })});
    }

    void alongKeys(const std::string& who, const std::string& what, const std::vector<Value>& keys) {
        using C = SpineConstraint;
        i32 at = -1;
        for (usize i = 0; i < m_file.constraints.size(); ++i)
            if (m_file.constraints[i].kind == C::Kind::Along && m_file.constraints[i].name == who) at = static_cast<i32>(i);
        if (at < 0 || keys.empty()) return;
        m_now.seconds = std::max(m_now.seconds, lastOf(keys));
        const auto one = [&](C::AlongValue to, std::string_view before) {
            m_now.constraints.push_back({at, to, channel(keys, 0, [&](const Value& k) { return !k["value"].null() ? k["value"].real() : k[before].real(); })});
        };
        if (what == "position") one(C::Position, "position");
        else if (what == "spacing") one(C::Spacing, "spacing");
        else if (what == "mix")
            for (const C::AlongValue to : {C::AlongRotate, C::AlongX, C::AlongY})
                m_now.constraints.push_back({at, to, channel(keys, static_cast<usize>(to - C::AlongRotate), [&](const Value& k) {
                                                 float all[C::kAlongValues];
                                                 alongMixes(k, all);
                                                 return all[to];
                                             })});
    }

    void bendKeys(const std::string& skin, i32 slot, const std::string& shape, const std::vector<Value>& keys) {
        if (keys.empty()) return;
        m_now.seconds = std::max(m_now.seconds, lastOf(keys));
        usize size = 0;
        for (const SpineSkin& s : m_file.skins)
            for (const SpineShape& h : s.shapes)
                if (s.name == skin && h.slot == slot && h.name == shape) size = h.pulls.size() * 2;
        if (size == 0) return;
        SpineAnimation::Bend bend{.skin = skin, .shape = shape, .slot = slot, .keys = {}, .along = {}};
        for (const Value& k : keys) {
            std::vector<float> moves(size, 0.0f);
            const auto& all = k["vertices"].list();
            const usize from = static_cast<usize>(std::max(k["offset"].integer(), 0));
            for (usize i = 0; i < all.size() && from + i < size; ++i) moves[from + i] = all[i].real();
            bend.keys.push_back(std::move(moves));
        }
        // Its curves say how much of the way to the next key: 0 to 1.
        bend.along = channel(keys, 0, [](const Value&) { return 0.0f; });
        for (usize i = 0; i < bend.along.keys.size(); ++i) {
            auto& k = bend.along.keys[i];
            const auto whole = static_cast<float>(i);
            if (k.next == SpineChannel::Key::Next::Curved && m_old) { // made without a way to go, above
                const Value& c = keys[i]["curve"];
                k.curve.y = c.kind == Value::Kind::List && c.list().size() > 3 ? c.list()[1].real() : keys[i]["c2"].real(0.0);
                k.curve.w = c.kind == Value::Kind::List && c.list().size() > 3 ? c.list()[3].real() : keys[i]["c4"].real(1.0);
            }
            k.value = whole;
            k.curve.y += whole, k.curve.w += whole;
        }
        m_now.bends.push_back(std::move(bend));
    }

    void orderKeys(const std::vector<Value>& keys) {
        const usize n = m_file.slots.size();
        for (const Value& k : keys) {
            SpineAnimation::Order order;
            order.time = std::max(k["time"].real(), m_now.orders.empty() ? 0.0f : m_now.orders.back().time);
            m_now.seconds = std::max(m_now.seconds, order.time);
            // Those that are named go so many places from where they are at first; the others fill the rest, in their order.
            order.slots.assign(n, -1);
            std::vector<bool> placed(n, false);
            for (const Value& o : k["offsets"].list()) {
                const i32 slot = named(m_file.slots, o["slot"].str());
                const i64 to = i64{slot} + o["offset"].integer();
                if (slot < 0 || to < 0 || to >= static_cast<i64>(n) || order.slots[static_cast<usize>(to)] >= 0 || placed[static_cast<usize>(slot)]) continue;
                order.slots[static_cast<usize>(to)] = slot;
                placed[static_cast<usize>(slot)] = true;
            }
            usize next = 0;
            for (i32& at : order.slots) {
                if (at >= 0) continue;
                while (placed[next]) ++next;
                at = static_cast<i32>(next++);
            }
            m_now.orders.push_back(std::move(order));
        }
    }

    const Value& m_v;
    SpineFile m_file;
    SpineAnimation m_now;
    bool m_old = false;
    std::set<std::string> m_missing;
};

std::string_view trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

} // namespace

bool isSpineJson(std::string_view start) {
    start = start.substr(0, 1024);
    const usize skeleton = start.find("\"skeleton\"");
    return skeleton != std::string_view::npos && start.find("\"spine\"", skeleton) != std::string_view::npos;
}

float SpineChannel::at(float time, float setup) const {
    if (keys.empty() || time < keys.front().time) return setup;
    const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const Key& k) { return t < k.time; });
    const Key& a = *(next - 1);
    if (next == keys.end() || a.next == Key::Next::Held || next->time <= a.time) return a.value;
    const float t = (time - a.time) / (next->time - a.time);
    if (a.next == Key::Next::Straight) return a.value + (next->value - a.value) * t;
    // The curve's own way along, where its time is this one: its times only rise.
    const auto cubic = [](float p0, float p1, float p2, float p3, float s) {
        const float r = 1.0f - s;
        return p0 * r * r * r + 3.0f * p1 * r * r * s + 3.0f * p2 * r * s * s + p3 * s * s * s;
    };
    const float x1 = std::clamp(a.curve.x, a.time, next->time), x2 = std::clamp(a.curve.z, a.time, next->time);
    float low = 0.0f, high = 1.0f, s = t;
    for (int i = 0; i < 20; ++i) {
        s = (low + high) * 0.5f;
        (cubic(a.time, x1, x2, next->time, s) < time ? low : high) = s;
    }
    return cubic(a.value, a.curve.y, a.curve.w, next->value, s);
}

std::optional<SpineFile> readSpineFile(std::string_view json, std::string* error) {
    try {
        const Value v = Json(json).read();
        return Reader(v).read();
    } catch (const Broken& e) {
        if (error) *error = e.what();
        return std::nullopt;
    }
}

vec2 SpineAtlas::Region::place(vec2 uv) const {
    // In the cut picture's pixels, from its top left.
    const vec2 p{uv.x * whole.x - cut.x, uv.y * whole.y - (whole.y - cut.y - size.y)};
    switch (turned) {
    case 90: return at + vec2{p.y, size.x - p.x};
    case 180: return at + vec2{size.x - p.x, size.y - p.y};
    case 270: return at + vec2{size.y - p.y, p.x};
    default: return at + p;
    }
}

const SpineAtlas::Region* SpineAtlas::find(std::string_view name) const {
    const auto it = std::ranges::find(regions, name, &Region::name);
    return it == regions.end() ? nullptr : &*it;
}

std::optional<SpineAtlas> readSpineAtlas(std::string_view text, std::string* error) {
    SpineAtlas atlas;
    bool inPage = false, sized = false;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    const auto finish = [&] { // a region that wasn't cut says nothing of it
        if (atlas.regions.empty()) return;
        SpineAtlas::Region& r = atlas.regions.back();
        if (r.whole.x <= 0.0f || r.whole.y <= 0.0f) r.whole = r.size;
    };
    while (!text.empty()) {
        const usize end = text.find('\n');
        const std::string_view line = trimmed(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (line.empty()) {
            finish();
            inPage = false;
            continue;
        }
        const usize colon = line.find(':');
        if (!inPage) {
            atlas.pages.push_back({std::string(line), {}, false});
            inPage = sized = true; // its own lines first
            continue;
        }
        if (colon == std::string_view::npos) {
            if (!sized) finish();
            sized = false;
            atlas.regions.push_back({});
            atlas.regions.back().name = line;
            atlas.regions.back().page = static_cast<i32>(atlas.pages.size()) - 1;
            continue;
        }
        const std::string_view key = trimmed(line.substr(0, colon)), value = trimmed(line.substr(colon + 1));
        float n[4] = {};
        usize count = 0;
        for (std::string_view rest = value; !rest.empty() && count < 4;) {
            const usize comma = rest.find(',');
            const std::string part(trimmed(rest.substr(0, comma)));
            const float number = std::strtof(part.c_str(), nullptr);
            n[count++] = std::isfinite(number) ? std::clamp(number, -1.0e6f, 1.0e6f) : 0.0f;
            rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 1);
        }
        if (sized) {
            SpineAtlas::Page& page = atlas.pages.back();
            if (key == "size") page.size = {n[0], n[1]};
            else if (key == "pma") page.premultiplied = value == "true";
            continue;
        }
        SpineAtlas::Region& r = atlas.regions.back();
        if (key == "bounds") r.at = {n[0], n[1]}, r.size = {n[2], n[3]};
        else if (key == "offsets") r.cut = {n[0], n[1]}, r.whole = {n[2], n[3]};
        else if (key == "xy") r.at = {n[0], n[1]}; // as it was before 4.0
        else if (key == "size") r.size = {n[0], n[1]};
        else if (key == "orig") r.whole = {n[0], n[1]};
        else if (key == "offset") r.cut = {n[0], n[1]};
        else if (key == "rotate") r.turned = value == "true" ? 90 : value == "false" ? 0 : static_cast<i32>(n[0]);
    }
    finish();
    if (atlas.pages.empty() || atlas.regions.empty()) {
        if (error) *error = "it has no pictures: is it Spine's atlas?";
        return std::nullopt;
    }
    for (const SpineAtlas::Page& p : atlas.pages)
        if (p.size.x <= 0.0f || p.size.y <= 0.0f) {
            if (error) *error = std::format("it doesn't say how large {} is", p.image);
            return std::nullopt;
        }
    return atlas;
}

} // namespace ayana::assets
