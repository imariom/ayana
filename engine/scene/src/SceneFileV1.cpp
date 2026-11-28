// Reader for version 1 scene files (D-025). Version 2 (D-034) replaced the format;
// v1 files still load (and save as v2), see readScene().

#include "SceneFileV1.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

namespace {

// --- Reading ----------------------------------------------------------------------------

std::vector<std::string> tokenize(std::string_view line, bool& ok) {
    std::vector<std::string> out;
    ok = true;
    usize i = 0;
    while (i < line.size()) {
        if (line[i] == ' ' || line[i] == '\t' || line[i] == '\r') {
            ++i;
            continue;
        }
        if (line[i] == '#') break; // comment
        std::string tok;
        if (line[i] == '"') {
            ++i;
            bool closed = false;
            while (i < line.size()) {
                const char c = line[i++];
                if (c == '"') {
                    closed = true;
                    break;
                }
                if (c == '\\' && i < line.size()) {
                    const char n = line[i++];
                    tok += n == 'n' ? '\n' : n;
                } else {
                    tok += c;
                }
            }
            if (!closed) ok = false;
            out.push_back("\"" + tok); // marker: quoted string
            continue;
        }
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r') tok += line[i++];
        out.push_back(tok);
    }
    return out;
}

struct ParseError {
    std::string message;
};

class Cursor {
public:
    Cursor(const std::vector<std::string>& t, usize start, int line) : m_t(t), m_i(start), m_line(line) {}
    bool more() const { return m_i < m_t.size(); }
    std::string word() { return raw("a key"); }
    std::string string() {
        std::string s = raw("a string");
        if (s.empty() || s[0] != '"') fail("expected a quoted string");
        return s.substr(1);
    }
    float number() {
        const std::string s = raw("a number");
        // strtof: float from_chars needs a newer macOS deployment target. The C locale
        // (the default; the editor never calls setlocale) uses '.' as the decimal point.
        char* end = nullptr;
        const float v = std::strtof(s.c_str(), &end);
        if (s.empty() || end != s.c_str() + s.size()) fail("expected a number, got '" + s + "'");
        return v;
    }
    i32 integer() {
        const std::string s = raw("an integer");
        i32 v = 0;
        const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
        if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) fail("expected an integer, got '" + s + "'");
        return v;
    }
    bool boolean() { return integer() != 0; }
    math::vec2 vec2() {
        const float x = number();
        return {x, number()};
    }
    math::vec3 vec3() {
        const float x = number(), y = number();
        return {x, y, number()};
    }
    math::vec4 vec4() {
        const float x = number(), y = number(), z = number();
        return {x, y, z, number()};
    }
    [[noreturn]] void fail(const std::string& msg) const { throw ParseError{"line " + std::to_string(m_line) + ": " + msg}; }
    void unknown(const std::string& key, const char* component) const {
        fail(std::format("unknown {} key '{}'", component, key));
    }

private:
    std::string raw(const char* what) {
        if (m_i >= m_t.size()) fail(std::string("expected ") + what);
        return m_t[m_i++];
    }
    const std::vector<std::string>& m_t;
    usize m_i;
    int m_line;
};

render::MeshId parseMesh(Cursor& c) {
    const std::string s = c.string();
    if (s == "sphere") return render::MeshId::Sphere;
    if (s == "cube") return render::MeshId::Cube;
    c.fail("unknown mesh '" + s + "'");
}

physics::BodyType parseBody(Cursor& c) {
    const std::string s = c.string();
    if (s == "static") return physics::BodyType::Static;
    if (s == "kinematic") return physics::BodyType::Kinematic;
    if (s == "dynamic") return physics::BodyType::Dynamic;
    c.fail("unknown body type '" + s + "'");
}

ColliderShape2D parseShape(Cursor& c) {
    const std::string s = c.string();
    if (s == "box") return ColliderShape2D::Box;
    if (s == "circle") return ColliderShape2D::Circle;
    if (s == "capsule") return ColliderShape2D::Capsule;
    c.fail("unknown collider shape '" + s + "'");
}

void parseComponent(const std::string& kind, Cursor& c, Scene& scene, EntityId e) {
    if (kind == "camera") {
        CameraComponent v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "fov") v.fovYDegrees = c.number();
            else if (k == "near") v.nearPlane = c.number();
            else if (k == "far") v.farPlane = c.number();
            else if (k == "mode") v.mode = c.string() == "2d" ? CameraComponent::Mode::Orthographic2D : CameraComponent::Mode::Perspective;
            else if (k == "ppu") v.pixelsPerUnit = c.number();
            else if (k == "pixel_perfect") v.pixelPerfect = c.boolean();
            else if (k == "view_height") v.viewHeight = c.number();
            else c.unknown(k, "camera");
        }
        scene.set(e, v);
    } else if (kind == "light") {
        Light v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "color") v.color = c.vec3();
            else if (k == "intensity") v.intensity = c.number();
            else c.unknown(k, "light");
        }
        scene.set(e, v);
    } else if (kind == "mesh") {
        MeshRenderer v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "mesh") v.mesh = parseMesh(c);
            else if (k == "model") v.model = c.string();
            else if (k == "color") v.material.baseColor = c.vec3();
            else if (k == "metallic") v.material.metallic = c.number();
            else if (k == "roughness") v.material.roughness = c.number();
            else c.unknown(k, "mesh");
        }
        scene.set(e, v);
    } else if (kind == "sprite") {
        SpriteRenderer v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "texture") v.texture = c.string();
            else if (k == "columns") v.columns = c.integer();
            else if (k == "rows") v.rows = c.integer();
            else if (k == "first") v.firstFrame = c.integer();
            else if (k == "count") v.frameCount = c.integer();
            else if (k == "fps") v.fps = c.number();
            else if (k == "color") v.color = c.vec4();
            else if (k == "order") v.order = c.integer();
            else if (k == "flip_x") v.flipX = c.boolean();
            else if (k == "ppu") v.pixelsPerUnit = c.number();
            else c.unknown(k, "sprite");
        }
        scene.set(e, v);
    } else if (kind == "tilemap") {
        Tilemap v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "tileset") v.tileset = c.string();
            else if (k == "columns") v.columns = c.integer();
            else if (k == "rows") v.rows = c.integer();
            else if (k == "active") v.activeLayer = c.integer();
            else c.unknown(k, "tilemap");
        }
        scene.set(e, std::move(v));
    } else if (kind == "layer") {
        Tilemap* tilemap = scene.get<Tilemap>(e);
        if (!tilemap) c.fail("'layer' before 'tilemap'");
        TileLayer v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "name") v.name = c.string();
            else if (k == "order") v.order = c.integer();
            else if (k == "visible") v.visible = c.boolean();
            else if (k == "collision") v.collision = c.boolean();
            else c.unknown(k, "layer");
        }
        tilemap->layers.push_back(std::move(v));
    } else if (kind == "cells") {
        Tilemap* tilemap = scene.get<Tilemap>(e);
        if (!tilemap || tilemap->layers.empty()) c.fail("'cells' before 'layer'");
        TileLayer& layer = tilemap->layers.back();
        while (c.more()) {
            const i32 x = c.integer(), y = c.integer();
            layer.set(x, y, c.integer());
        }
    } else if (kind == "rigidbody2d") {
        RigidBody2D v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "type") v.type = parseBody(c);
            else if (k == "gravity") v.gravityScale = c.number();
            else if (k == "damping") v.linearDamping = c.number();
            else if (k == "fixed_rotation") v.fixedRotation = c.boolean();
            else c.unknown(k, "rigidbody2d");
        }
        scene.set(e, v);
    } else if (kind == "collider2d") {
        Collider2D v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "shape") v.shape = parseShape(c);
            else if (k == "size") v.size = c.vec2();
            else if (k == "radius") v.radius = c.number();
            else if (k == "offset") v.offset = c.vec2();
            else if (k == "friction") v.friction = c.number();
            else if (k == "restitution") v.restitution = c.number();
            else if (k == "density") v.density = c.number();
            else if (k == "sensor") v.sensor = c.boolean();
            else c.unknown(k, "collider2d");
        }
        scene.set(e, v);
    } else if (kind == "rotator") {
        Rotator v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "axis") v.axis = c.vec3();
            else if (k == "speed") v.degreesPerSecond = c.number();
            else c.unknown(k, "rotator");
        }
        scene.set(e, v);
    } else if (kind == "script") {
        LuaScript v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "path") v.path = c.string();
            else c.unknown(k, "script");
        }
        scene.set(e, v);
    } else if (kind == "audio") {
        AudioSource v;
        while (c.more()) {
            const std::string k = c.word();
            if (k == "enabled") v.enabled = c.boolean();
            else if (k == "clip") v.clip = c.string();
            else if (k == "volume") v.volume = c.number();
            else if (k == "pitch") v.pitch = c.number();
            else if (k == "loop") v.loop = c.boolean();
            else if (k == "play_on_start") v.playOnStart = c.boolean();
            else c.unknown(k, "audio");
        }
        scene.set(e, v);
    } else {
        c.fail("unknown entry '" + kind + "'");
    }
}

} // namespace

std::optional<Scene> readSceneV1(std::string_view text, std::string* error) {
    std::istringstream in{std::string(text)};
    std::string line;
    int lineNo = 0;
    std::optional<Scene> scene;
    std::unordered_map<i32, EntityId> ids; // file id -> scene id
    EntityId current = kNoEntity;
    try {
        while (std::getline(in, line)) {
            ++lineNo;
            bool ok = true;
            const std::vector<std::string> tok = tokenize(line, ok);
            Cursor c(tok, 1, lineNo);
            if (!ok) c.fail("unterminated string");
            if (tok.empty()) continue;
            const std::string& head = tok[0];
            if (!scene) {
                if (head != "ayana-scene") c.fail("not an Ayana scene file");
                const i32 version = c.integer();
                if (version != 1) c.fail(std::format("unsupported scene version {}", version));
                scene.emplace("Untitled");
                continue;
            }
            if (head == "name" && current == kNoEntity) {
                scene->setName(c.string());
            } else if (head == "entity") {
                if (current != kNoEntity) c.fail("'entity' inside an entity (missing 'end')");
                const i32 fileId = c.integer();
                const EntityId id = scene->create(c.string());
                ids[fileId] = id;
                current = id;
            } else if (head == "end") {
                if (current == kNoEntity) c.fail("'end' outside an entity");
                current = kNoEntity;
            } else if (current == kNoEntity) {
                c.fail("unexpected '" + head + "' outside an entity");
            } else if (head == "parent") {
                const i32 p = c.integer();
                if (p >= 0) {
                    const auto it = ids.find(p);
                    if (it == ids.end()) c.fail(std::format("parent {} is not defined before its child", p));
                    scene->setParent(current, it->second, kNoEntity, false); // keeps file order (appended last)
                }
            } else if (head == "active") {
                scene->info(current).active = c.boolean();
            } else if (head == "tag") {
                scene->info(current).tag = c.string();
            } else if (head == "transform") {
                scene->transform(current).position = c.vec3();
                const math::vec4 q = c.vec4();
                math::quat rot{q.x, q.y, q.z, q.w};
                // Keep the written value (exact round trip) unless it is clearly not a unit quaternion.
                if (std::abs(math::dot(rot, rot) - 1.0f) > 1e-4f) rot = math::normalize(rot);
                scene->transform(current).rotation = rot;
                scene->transform(current).scale = c.vec3();
            } else {
                parseComponent(head, c, *scene, current);
            }
        }
    } catch (const ParseError& e) {
        if (error) *error = e.message;
        return std::nullopt;
    }
    if (!scene) {
        if (error) *error = "empty file";
        return std::nullopt;
    }
    if (current != kNoEntity) {
        if (error) *error = "missing 'end' at the end of the file";
        return std::nullopt;
    }
    return scene;
}

} // namespace ayana::scene
