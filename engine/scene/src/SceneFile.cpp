#include "ayana/scene/SceneFile.h"

#include "ayana/scene/MapImport.h"
#include "ayana/scene/SpineImport.h"

#include "ayana/core/Files.h"
#include "ayana/core/LoadTime.h"
#include "SceneFileV1.h"

#include "ayana/scene/Prefab.h"
#include "ayana/scene/SceneDelta.h"
#include "ayana/scene/ScriptList.h"

#include "ayana/core/Log.h"
#include "ayana/reflect/Registry.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace ayana::scene {

namespace {

using reflect::FieldInfo;
using reflect::Kind;
using reflect::TypeDesc;
using reflect::TypeInfo;

bool isTileLayer(const TypeInfo& t) { return t.id == reflect::typeId<TileLayer>(); }

// ---- Writing ---------------------------------------------------------------------------

std::string quote(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') {
            out += "\\n";
            continue;
        }
        out += c;
    }
    return out + '"';
}

// Shortest text that reads back to the same value.
std::string num(float v) { return std::format("{}", v); }
std::string num(double v) { return std::format("{}", v); }

class Writer {
public:
    Writer(const Scene& scene, const assets::AssetDatabase* assets, PrefabLibrary* prefabs)
        : m_scene(scene), m_assets(assets), m_prefabs(prefabs) {}

    std::string run() {
        m_out = std::format("# Ayana scene (docs/DECISIONS.md D-034)\nayana-scene {}\nname {}\n", kSceneFileVersion,
                            quote(m_scene.name()));
        std::vector<const TypeInfo*> components;
        for (const TypeInfo* t : reflect::registry().components())
            if (!t->attributes.flag("Transient")) components.push_back(t);

        ecs::World& world = const_cast<ecs::World&>(m_scene.world()); // ComponentOps::get isn't const; we only read
        for (const EntityId id : m_scene.all()) {
            if (instanceEntity(id, components, world)) continue;
            m_out += std::format("\nentity {} {{\n", m_scene.guid(id).toString());
            if (const EntityId parent = m_scene.parent(id); parent != kNoEntity)
                m_out += std::format("  parent {}\n", m_scene.guid(parent).toString());
            for (const TypeInfo* t : components) {
                const void* c = t->component->get(world, id);
                if (!c) continue;
                m_out += std::format("  {} {{\n", t->name);
                fields(*t, c, 2);
                m_out += "  }\n";
            }
            m_out += "}\n";
        }
        return std::move(m_out);
    }

private:
    void indent(int depth) { m_out.append(static_cast<usize>(depth) * 2, ' '); }

    std::string assetRef(const std::string& path) const {
        if (m_assets)
            if (const Guid g = m_assets->guidOf(path)) return '@' + g.toString() + ' ' + quote(path);
        return quote(path);
    }

    // Prefab instances (D-037): the prefab plus overrides. Returns false for other entities
    // (and for instances whose prefab can't be loaded: those are written in full, with their link).
    bool instanceEntity(EntityId id, const std::vector<const TypeInfo*>& components, ecs::World& world) {
        const PrefabLink* link = m_scene.get<PrefabLink>(id);
        if (!link) return false;
        const EntityId root = m_scene.find(link->instance);
        if (root == kNoEntity) return false; // its instance is gone: a plain object
        const Scene* prefab = m_prefabs ? m_prefabs->get(link->prefab) : nullptr;
        const EntityId src = prefab ? prefab->find(link->source) : kNoEntity;
        const Guid guid = m_scene.guid(id);
        const bool isRoot = root == id;
        if (src == kNoEntity) { // no prefab to compare with: everything, plus the link
            m_out += std::format("\nentity {} {{\n", guid.toString());
            if (const EntityId parent = m_scene.parent(id); parent != kNoEntity)
                m_out += std::format("  parent {}\n", m_scene.guid(parent).toString());
            if (isRoot) m_out += "  prefab " + assetRef(link->prefab) + "\n";
            else m_out += std::format("  part {}\n", link->instance.toString());
            m_out += std::format("  source {}\n", link->source.toString());
            for (const TypeInfo* t : components)
                if (const void* c = t->component->get(world, id)) {
                    m_out += std::format("  {} {{\n", t->name);
                    fields(*t, c, 2);
                    m_out += "  }\n";
                }
            m_out += "}\n";
            return true;
        }
        // Overrides: components the prefab doesn't have, fields that differ, components removed.
        std::string body;
        std::swap(body, m_out);
        ecs::World& prefabWorld = const_cast<ecs::World&>(prefab->world());
        for (const TypeInfo* t : components) {
            const void* mine = t->component->get(world, id);
            const void* theirs = t->component->get(prefabWorld, src);
            if (t->id == reflect::typeId<Scripts>()) { // by entry and property, not as one field (D-095)
                scriptOverrides(static_cast<const Scripts*>(theirs), static_cast<const Scripts*>(mine));
                continue;
            }
            if (!mine && theirs) {
                m_out += std::format("  removedComponent {}\n", t->name);
            } else if (mine && !theirs) {
                m_out += std::format("  {} {{\n", t->name);
                fields(*t, mine, 2);
                m_out += "  }\n";
            } else if (mine && !sameComponentValues(*t, mine, theirs)) {
                m_out += std::format("  {} {{\n", t->name);
                fields(*t, mine, 2, theirs);
                m_out += "  }\n";
            }
        }
        std::swap(body, m_out);
        if (isRoot) {
            m_out += std::format("\nentity {} {{\n", guid.toString());
            if (const EntityId parent = m_scene.parent(id); parent != kNoEntity)
                m_out += std::format("  parent {}\n", m_scene.guid(parent).toString());
            m_out += "  prefab " + assetRef(link->prefab) + "\n";
            m_out += std::format("  source {}\n", link->source.toString());
            // Parts the instance removed.
            std::vector<Guid> present;
            for (const EntityId e : instanceEntities(m_scene, id)) present.push_back(m_scene.get<PrefabLink>(e)->source);
            std::string removed;
            for (const EntityId p : prefab->all())
                if (p != src && prefab->isDescendantOf(p, src) &&
                    std::find(present.begin(), present.end(), prefab->guid(p)) == present.end())
                    removed += (removed.empty() ? "" : " ") + prefab->guid(p).toString();
            if (!removed.empty()) m_out += "  removedParts [" + removed + "]\n";
        } else {
            // A part with nothing to say is rebuilt from the prefab with the Guid partGuid() gives it.
            if (body.empty() && guid == partGuid(link->instance, link->source)) return true;
            m_out += std::format("\nentity {} {{\n", guid.toString());
            m_out += std::format("  part {}\n", link->instance.toString());
            m_out += std::format("  source {}\n", link->source.toString());
        }
        m_out += body;
        m_out += "}\n";
        return true;
    }

    // An instance's Scripts: what it changed from the prefab's list. Either may be absent (an empty list).
    void scriptOverrides(const Scripts* prefab, const Scripts* instance) {
        const ScriptListDiff diff = diffScripts(prefab ? *prefab : Scripts{}, instance ? *instance : Scripts{});
        if (diff.empty()) return;
        const TypeInfo& entry = *reflect::registry().find(reflect::typeId<ScriptEntry>());
        auto line = [&](const char* name, const void* v, int depth) { // an entry field, under its own name
            const FieldInfo& field = *entry.field(name);
            indent(depth);
            m_out += name;
            m_out += ' ';
            value(&field, *field.type, v, depth);
            m_out += '\n';
        };
        auto ids = [&](const char* name, const std::vector<Guid>& list) {
            if (list.empty()) return;
            m_out += std::format("    {} [", name);
            for (usize i = 0; i < list.size(); ++i) m_out += (i ? " " : "") + list[i].toString();
            m_out += "]\n";
        };

        m_out += "  Scripts {\n";
        if (!diff.changed.empty()) {
            m_out += "    changed [\n";
            for (const ScriptEntryChange& c : diff.changed) {
                m_out += std::format("      {{\n        id {}\n        base {{\n", c.id.toString());
                line("language", &c.base.language, 5);
                if (c.base.language == ScriptLanguage::Lua) line("path", &c.base.path, 5);
                else line("className", &c.base.className, 5);
                m_out += "        }\n";
                if (c.language) line("language", &*c.language, 4);
                if (c.path) line("path", &*c.path, 4);
                if (c.className) line("className", &*c.className, 4);
                if (c.enabled) line("enabled", &*c.enabled, 4);
                if (!c.properties.empty()) line("properties", &c.properties, 4);
                if (!c.removedProperties.empty()) {
                    m_out += "        removedProperties [";
                    for (usize i = 0; i < c.removedProperties.size(); ++i)
                        m_out += (i ? " " : "") + quote(c.removedProperties[i]);
                    m_out += "]\n";
                }
                m_out += "      }\n";
            }
            m_out += "    ]\n";
        }
        if (!diff.added.empty()) {
            m_out += "    added [\n";
            for (const ScriptAddition& a : diff.added) {
                m_out += "      {\n";
                if (!a.after.isNull()) m_out += std::format("        after {}\n", a.after.toString());
                else if (a.first) m_out += "        first true\n";
                fields(entry, &a.entry, 4);
                m_out += "      }\n";
            }
            m_out += "    ]\n";
        }
        ids("removed", diff.removed);
        ids("order", diff.order);
        m_out += "  }\n";
    }

    // One "key value" line per field (only the ones that differ from `base`, when given).
    void fields(const TypeInfo& type, const void* object, int depth, const void* base = nullptr) {
        for (const FieldInfo& f : type.fields) {
            if (f.attributes.flag("Transient")) continue;
            if (base && reflect::valuesEqual(*f.type, f.get(object), f.get(base))) continue;
            indent(depth);
            m_out += f.name;
            m_out += ' ';
            value(&f, *f.type, f.get(object), depth);
            m_out += '\n';
        }
        if (isTileLayer(type)) tileCells(*static_cast<const TileLayer*>(object), depth);
    }

    // The cells of a tile layer: "cells [x y tile ...]", sorted (row, then column), 16 cells per line.
    void tileCells(const TileLayer& layer, int depth) {
        std::vector<std::tuple<i32, i32, i32>> cells;
        layer.forEach([&](i32 x, i32 y, i32 tile) { cells.emplace_back(y, x, tile); });
        std::sort(cells.begin(), cells.end());
        indent(depth);
        m_out += "cells [";
        for (usize i = 0; i < cells.size(); ++i) {
            if (i % 16 == 0) {
                m_out += '\n';
                indent(depth + 1);
            } else {
                m_out += "  ";
            }
            m_out += std::format("{} {} {}", std::get<1>(cells[i]), std::get<0>(cells[i]), std::get<2>(cells[i]));
        }
        if (!cells.empty()) {
            m_out += '\n';
            indent(depth);
        }
        m_out += "]\n";
    }

    void value(const FieldInfo* field, const TypeDesc& t, const void* v, int depth) {
        switch (t.kind) {
        case Kind::Bool: m_out += *static_cast<const bool*>(v) ? "true" : "false"; return;
        case Kind::Int: m_out += std::to_string(reflect::readInt(t, v)); return;
        case Kind::Float:
            m_out += t.size == 4 ? num(*static_cast<const float*>(v)) : num(*static_cast<const double*>(v));
            return;
        case Kind::String: {
            const std::string& s = *static_cast<const std::string*>(v);
            if (field && field->attributes.has("Asset") && !s.empty() && m_assets) {
                if (const Guid g = m_assets->guidOf(s)) {
                    m_out += '@' + g.toString() + ' ' + quote(s);
                    return;
                }
            }
            m_out += quote(s);
            return;
        }
        case Kind::Vec2: {
            const auto& a = *static_cast<const math::vec2*>(v);
            m_out += std::format("({} {})", num(a.x), num(a.y));
            return;
        }
        case Kind::Vec3: {
            const auto& a = *static_cast<const math::vec3*>(v);
            m_out += std::format("({} {} {})", num(a.x), num(a.y), num(a.z));
            return;
        }
        case Kind::Vec4: {
            const auto& a = *static_cast<const math::vec4*>(v);
            m_out += std::format("({} {} {} {})", num(a.x), num(a.y), num(a.z), num(a.w));
            return;
        }
        case Kind::Quat: {
            const auto& a = *static_cast<const math::quat*>(v);
            m_out += std::format("({} {} {} {})", num(a.x), num(a.y), num(a.z), num(a.w));
            return;
        }
        case Kind::Guid: m_out += static_cast<const Guid*>(v)->toString(); return;
        case Kind::Entity: {
            const EntityId e = *static_cast<const EntityId*>(v);
            m_out += m_scene.exists(e) ? m_scene.guid(e).toString() : "none";
            return;
        }
        case Kind::Enum: {
            const i64 n = reflect::readInt(t, v);
            const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
            const std::string_view name = info ? info->nameOf(n) : std::string_view{};
            m_out += name.empty() ? std::to_string(n) : std::string(name);
            return;
        }
        case Kind::Struct: {
            const TypeInfo* st = reflect::registry().find(t.type);
            AYANA_VERIFY(st != nullptr, "unreflected struct in a component");
            m_out += "{\n";
            fields(*st, v, depth + 1);
            indent(depth);
            m_out += '}';
            return;
        }
        case Kind::Vector: {
            const usize n = t.vector.size(v);
            void* vec = const_cast<void*>(v); // VectorOps::at isn't const; we only read
            m_out += '[';
            const bool structs = t.element->kind == Kind::Struct;
            for (usize i = 0; i < n; ++i) {
                if (structs) {
                    m_out += '\n';
                    indent(depth + 1);
                } else if (i) {
                    m_out += ' ';
                }
                value(field, *t.element, t.vector.at(vec, i), depth + 1);
            }
            if (structs && n) {
                m_out += '\n';
                indent(depth);
            }
            m_out += ']';
            return;
        }
        }
    }

    const Scene& m_scene;
    const assets::AssetDatabase* m_assets;
    PrefabLibrary* m_prefabs;
    std::string m_out;
};

// ---- Reading ---------------------------------------------------------------------------

struct ParseError {
    std::string message;
};

struct Token {
    enum Kind : u8 { Word, String, Open, Close, End } kind = End;
    std::string text;
    int line = 0;
};

std::vector<Token> tokenize(std::string_view s) {
    std::vector<Token> out;
    int line = 1;
    usize i = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '\n') {
            ++line;
            ++i;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
        } else if (c == '#') {
            while (i < s.size() && s[i] != '\n') ++i;
        } else if (c == '{' || c == '[' || c == '(') {
            out.push_back({Token::Open, std::string(1, c), line});
            ++i;
        } else if (c == '}' || c == ']' || c == ')') {
            out.push_back({Token::Close, std::string(1, c), line});
            ++i;
        } else if (c == '"') {
            const int start = line;
            std::string text;
            ++i;
            bool closed = false;
            while (i < s.size()) {
                const char ch = s[i++];
                if (ch == '"') {
                    closed = true;
                    break;
                }
                if (ch == '\n') ++line;
                if (ch == '\\' && i < s.size()) {
                    const char n = s[i++];
                    text += n == 'n' ? '\n' : n;
                } else {
                    text += ch;
                }
            }
            if (!closed) throw ParseError{std::format("line {}: unterminated string", start)};
            out.push_back({Token::String, std::move(text), start});
        } else {
            const usize start = i;
            while (i < s.size() && std::string_view(" \t\r\n{}[]()\"#").find(s[i]) == std::string_view::npos) ++i;
            out.push_back({Token::Word, std::string(s.substr(start, i - start)), line});
        }
    }
    out.push_back({Token::End, "end of file", line});
    return out;
}

// A parsed value: a word (number, name, Guid, @asset), a string, a (tuple),
// a [list] or a { block } of key/value pairs.
struct Node {
    enum Kind : u8 { Word, String, Tuple, List, Block } kind = Word;
    std::string text;              // Word / String
    std::string hint;              // a Word "@guid" followed by a "path" string
    int line = 0;
    std::vector<Node> items;       // Tuple / List: values; Block: values, parallel to keys
    std::vector<std::string> keys; // Block
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : m_t(std::move(tokens)) {}

    const Token& peek() const { return m_t[m_i]; }
    const Token& next() {
        const Token& t = m_t[m_i];
        if (t.kind != Token::End) ++m_i;
        return t;
    }
    [[noreturn]] static void fail(const Token& t, const std::string& msg) {
        throw ParseError{std::format("line {}: {}", t.line, msg)};
    }
    std::string word(const char* what) {
        const Token& t = next();
        if (t.kind != Token::Word) fail(t, std::format("expected {}, found '{}'", what, t.text));
        return t.text;
    }

    Node value() {
        const Token& t = next();
        Node n;
        n.line = t.line;
        switch (t.kind) {
        case Token::Word:
            n.kind = Node::Word;
            n.text = t.text;
            if (n.text.starts_with('@') && peek().kind == Token::String) n.hint = next().text;
            return n;
        case Token::String:
            n.kind = Node::String;
            n.text = t.text;
            return n;
        case Token::Open: {
            if (t.text == "{") return block(t);
            n.kind = t.text == "(" ? Node::Tuple : Node::List;
            const char close = t.text == "(" ? ')' : ']';
            while (!(peek().kind == Token::Close && peek().text[0] == close)) {
                if (peek().kind == Token::End || peek().kind == Token::Close)
                    fail(peek(), std::format("expected '{}'", close));
                n.items.push_back(value());
            }
            next();
            return n;
        }
        case Token::Close:
        case Token::End: break;
        }
        fail(t, std::format("unexpected '{}'", t.text));
    }

    Node block(const Token& open) {
        Node n;
        n.kind = Node::Block;
        n.line = open.line;
        while (!(peek().kind == Token::Close && peek().text == "}")) {
            if (peek().kind == Token::End) fail(peek(), "missing '}'");
            n.keys.push_back(word("a field or component name"));
            n.items.push_back(value());
        }
        next();
        return n;
    }

    Node expectBlock() {
        const Token& t = next();
        if (t.kind != Token::Open || t.text != "{") fail(t, std::format("expected '{{', found '{}'", t.text));
        return block(t);
    }

private:
    std::vector<Token> m_t;
    usize m_i = 0;
};

class Reader {
public:
    Reader(Scene& scene, const assets::AssetDatabase* assets, std::vector<std::string>& warnings)
        : m_scene(scene), m_assets(assets), m_warnings(warnings) {}

    [[noreturn]] static void fail(const Node& n, const std::string& msg) {
        throw ParseError{std::format("line {}: {}", n.line, msg)};
    }
    void warn(const Node& n, const std::string& msg) { m_warnings.push_back(std::format("line {}: {}", n.line, msg)); }

    void fields(const TypeInfo& type, void* object, const Node& block) {
        for (usize i = 0; i < block.keys.size(); ++i) {
            const std::string& key = block.keys[i];
            const Node& v = block.items[i];
            if (isTileLayer(type) && key == "cells") {
                tileCells(*static_cast<TileLayer*>(object), v);
                continue;
            }
            const FieldInfo* f = type.field(key);
            if (!f) {
                warn(v, std::format("{} has no field '{}' (skipped)", type.name, key));
                continue;
            }
            value(f, *f->type, f->get(object), v);
        }
    }

    // A Scripts block: the whole list (`entries`), or on a prefab instance the changes to the prefab's.
    void scripts(Scripts& list, const Node& block) {
        const auto isChange = [](const std::string& k) {
            return k == "changed" || k == "added" || k == "removed" || k == "order";
        };
        if (std::none_of(block.keys.begin(), block.keys.end(), isChange)) {
            fields(*reflect::registry().find(reflect::typeId<Scripts>()), &list, block);
            return;
        }
        ScriptListDiff diff;
        for (usize i = 0; i < block.keys.size(); ++i) {
            const std::string& key = block.keys[i];
            const Node& v = block.items[i];
            if (!isChange(key)) {
                warn(v, std::format("Scripts has no field '{}' (skipped)", key));
                continue;
            }
            if (v.kind != Node::List) fail(v, std::format("{}: expected [ ... ]", key));
            for (const Node& item : v.items) {
                if (key == "removed") diff.removed.push_back(guid(item));
                else if (key == "order") diff.order.push_back(guid(item));
                else if (item.kind != Node::Block) fail(item, std::format("{}: expected {{ ... }}", key));
                else if (key == "changed") diff.changed.push_back(scriptChange(item));
                else diff.added.push_back(scriptAddition(item));
            }
        }
        list = applyScripts(list, diff);
    }

    ScriptEntryChange scriptChange(const Node& block) {
        const TypeInfo& entry = *reflect::registry().find(reflect::typeId<ScriptEntry>());
        ScriptEntryChange c;
        ScriptEntry read;
        for (usize i = 0; i < block.keys.size(); ++i) {
            const std::string& key = block.keys[i];
            const Node& v = block.items[i];
            auto field = [&](void* into) { value(entry.field(key), *entry.field(key)->type, into, v); };
            if (key == "id") c.id = guid(v);
            else if (key == "base") {
                if (v.kind != Node::Block) fail(v, "base: expected { ... }");
                fields(entry, &c.base, v);
            } else if (key == "language") {
                field(&read.language);
                c.language = read.language;
            } else if (key == "path") {
                field(&read.path);
                c.path = read.path;
            } else if (key == "className") {
                field(&read.className);
                c.className = read.className;
            } else if (key == "enabled") {
                field(&read.enabled);
                c.enabled = read.enabled;
            } else if (key == "properties") {
                field(&c.properties);
            } else if (key == "removedProperties") {
                if (v.kind != Node::List) fail(v, "removedProperties: expected [ names ]");
                for (const Node& name : v.items) c.removedProperties.push_back(name.text);
            } else {
                warn(v, std::format("a changed script has no field '{}' (skipped)", key));
            }
        }
        c.base.id = c.id;
        return c;
    }

    ScriptAddition scriptAddition(const Node& block) {
        ScriptAddition a;
        Node entry;
        entry.kind = Node::Block;
        entry.line = block.line;
        for (usize i = 0; i < block.keys.size(); ++i) {
            if (block.keys[i] == "after") a.after = guid(block.items[i]);
            else if (block.keys[i] == "first") a.first = block.items[i].text == "true";
            else {
                entry.keys.push_back(block.keys[i]);
                entry.items.push_back(block.items[i]);
            }
        }
        fields(*reflect::registry().find(reflect::typeId<ScriptEntry>()), &a.entry, entry);
        return a;
    }

    static void tileCells(TileLayer& layer, const Node& n) {
        if (n.kind != Node::List || n.items.size() % 3 != 0) fail(n, "cells: expected [x y tile ...]");
        layer.clear();
        for (usize i = 0; i < n.items.size(); i += 3)
            layer.set(static_cast<i32>(integer(n.items[i])), static_cast<i32>(integer(n.items[i + 1])),
                      static_cast<i32>(integer(n.items[i + 2])));
    }

    static i64 integer(const Node& n) {
        i64 v = 0;
        const char* end = n.text.data() + n.text.size();
        if (n.kind != Node::Word || n.text.empty() || std::from_chars(n.text.data(), end, v).ptr != end)
            fail(n, std::format("expected an integer, found '{}'", n.text));
        return v;
    }
    static double number(const Node& n) {
        if (n.kind == Node::Word && !n.text.empty()) {
            char* end = nullptr;
            const double v = std::strtod(n.text.c_str(), &end);
            if (end && *end == '\0') return v;
        }
        fail(n, std::format("expected a number, found '{}'", n.text));
    }
    static void numbers(const Node& n, float* out, usize count) {
        if (n.kind != Node::Tuple || n.items.size() != count) fail(n, std::format("expected ({} numbers)", count));
        for (usize i = 0; i < count; ++i) out[i] = static_cast<float>(number(n.items[i]));
    }
    static Guid guid(const Node& n) {
        if (n.kind == Node::Word)
            if (const auto g = Guid::parse(n.text)) return *g;
        fail(n, std::format("expected a Guid, found '{}'", n.text));
    }

    void value(const FieldInfo* field, const TypeDesc& t, void* v, const Node& n) {
        switch (t.kind) {
        case Kind::Bool:
            if (n.kind != Node::Word || (n.text != "true" && n.text != "false")) fail(n, "expected true or false");
            *static_cast<bool*>(v) = n.text == "true";
            return;
        case Kind::Int: reflect::writeInt(t, v, integer(n)); return;
        case Kind::Float: reflect::writeFloat(t, v, number(n)); return;
        case Kind::String: {
            std::string& s = *static_cast<std::string*>(v);
            if (n.kind == Node::String) s = n.text;
            else if (n.kind == Node::Word && n.text.starts_with('@')) s = assetPath(n, field);
            else fail(n, "expected a string");
            return;
        }
        case Kind::Vec2: numbers(n, &static_cast<math::vec2*>(v)->x, 2); return;
        case Kind::Vec3: numbers(n, &static_cast<math::vec3*>(v)->x, 3); return;
        case Kind::Vec4: numbers(n, &static_cast<math::vec4*>(v)->x, 4); return;
        case Kind::Quat: {
            math::quat q;
            numbers(n, &q.x, 4);
            // Keep the written value (exact round trip) unless it's clearly not a unit quaternion.
            if (std::abs(math::dot(q, q) - 1.0f) > 1e-4f) q = math::normalize(q);
            *static_cast<math::quat*>(v) = q;
            return;
        }
        case Kind::Guid: *static_cast<Guid*>(v) = guid(n); return;
        case Kind::Entity: {
            EntityId& e = *static_cast<EntityId*>(v);
            if (n.kind == Node::Word && n.text == "none") {
                e = kNoEntity;
                return;
            }
            e = m_scene.find(guid(n));
            if (e == kNoEntity) warn(n, std::format("entity {} isn't in the scene (reference cleared)", n.text));
            return;
        }
        case Kind::Enum: {
            if (n.kind != Node::Word || n.text.empty()) fail(n, "expected an enum value");
            const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
            if (const auto e = info ? info->valueOf(n.text) : std::nullopt) {
                reflect::writeInt(t, v, *e);
            } else if (std::isdigit(static_cast<unsigned char>(n.text[0])) || n.text[0] == '-') {
                reflect::writeInt(t, v, integer(n));
            } else {
                fail(n, std::format("unknown value '{}'{}", n.text, info ? std::format(" for {}", info->name) : ""));
            }
            return;
        }
        case Kind::Struct: {
            const TypeInfo* st = reflect::registry().find(t.type);
            if (!st) fail(n, "unreflected struct type");
            if (n.kind != Node::Block) fail(n, "expected { ... }");
            fields(*st, v, n);
            return;
        }
        case Kind::Vector:
            if (n.kind != Node::List) fail(n, "expected [ ... ]");
            t.vector.resize(v, 0); // elements start from their defaults
            t.vector.resize(v, n.items.size());
            for (usize i = 0; i < n.items.size(); ++i) value(field, *t.element, t.vector.at(v, i), n.items[i]);
            return;
        }
    }

    // "@guid" ["path"]: the Guid decides; the path is the fallback when the Guid isn't known.
    std::string assetPath(const Node& n, const FieldInfo* field) {
        const auto g = Guid::parse(std::string_view(n.text).substr(1));
        if (!g) fail(n, std::format("bad asset reference '{}'", n.text));
        if (m_assets) {
            if (const assets::AssetInfo* a = m_assets->find(*g)) return a->path;
            warn(n, std::format("{}: asset {} not found{}", field ? std::string(field->name) : "asset", n.text,
                                n.hint.empty() ? std::string() : std::format(", using \"{}\"", n.hint)));
        }
        return n.hint;
    }

private:
    Scene& m_scene;
    const assets::AssetDatabase* m_assets;
    std::vector<std::string>& m_warnings;
};

struct EntityEntry {
    Guid guid;
    Node body;
    int line = 0;
};

Scene readV2(std::vector<Token> tokens, const assets::AssetDatabase* assets, std::vector<std::string>& warnings,
             PrefabLibrary* prefabs) {
    Parser p(std::move(tokens));
    p.word("ayana-scene"); // the header was checked by the caller
    p.word("the version");
    Scene scene("Untitled");
    std::vector<EntityEntry> entries;
    while (p.peek().kind != Token::End) {
        const Token& head = p.next();
        if (head.kind != Token::Word) Parser::fail(head, std::format("unexpected '{}'", head.text));
        if (head.text == "name") {
            const Token& t = p.next();
            if (t.kind != Token::String) Parser::fail(t, "expected the scene name as a string");
            scene.setName(t.text);
        } else if (head.text == "entity") {
            EntityEntry e;
            e.line = head.line;
            const std::string g = p.word("the entity's Guid");
            const auto parsed = Guid::parse(g);
            if (!parsed || parsed->isNull()) Parser::fail(head, std::format("bad entity Guid '{}'", g));
            e.guid = *parsed;
            e.body = p.expectBlock();
            entries.push_back(std::move(e));
        } else {
            Parser::fail(head, std::format("unexpected '{}'", head.text));
        }
    }

    auto value = [](const EntityEntry& e, const char* key) -> const Node* {
        for (usize i = 0; i < e.body.keys.size(); ++i)
            if (e.body.keys[i] == key) return &e.body.items[i];
        return nullptr;
    };
    Reader r(scene, assets, warnings);
    // Prefab parts that don't have the Guid partGuid() would give them (copied instances): instance -> source -> Guid.
    std::unordered_map<Guid, std::unordered_map<Guid, Guid>> partGuids;
    for (const EntityEntry& e : entries)
        if (const Node* part = value(e, "part"))
            if (const Node* source = value(e, "source")) partGuids[Reader::guid(*part)][Reader::guid(*source)] = e.guid;

    // Pass 1: create every entity (parents come first), so entity references resolve in pass 2.
    // Prefab instances (D-037) are rebuilt from their prefab here; their entries only hold overrides.
    for (const EntityEntry& e : entries) {
        EntityId parent = kNoEntity;
        if (const Node* pn = value(e, "parent")) {
            parent = scene.find(Reader::guid(*pn));
            if (parent == kNoEntity) Reader::fail(*pn, "the parent isn't defined before its child");
        }
        const Node* prefabNode = value(e, "prefab");
        const Node* partNode = value(e, "part");
        const Node* sourceNode = value(e, "source");
        if ((prefabNode || partNode) && !sourceNode)
            throw ParseError{std::format("line {}: a prefab instance needs its 'source'", e.line)};
        if (prefabNode) {
            const std::string path = prefabNode->kind == Node::String ? prefabNode->text : r.assetPath(*prefabNode, nullptr);
            std::vector<Guid> removed;
            if (const Node* rp = value(e, "removedParts")) {
                if (rp->kind != Node::List) Reader::fail(*rp, "removedParts: expected [ Guids ]");
                for (const Node& g : rp->items) removed.push_back(Reader::guid(g));
            }
            std::string why;
            const Scene* prefab = prefabs ? prefabs->get(path, &why) : nullptr;
            const auto explicitGuids = partGuids.find(e.guid);
            if (prefab && instantiatePrefab(scene, *prefab, path, parent, e.guid,
                                            explicitGuids != partGuids.end() ? &explicitGuids->second : nullptr,
                                            &removed) != kNoEntity)
                continue;
            r.warn(*prefabNode, std::format("prefab {} can't be loaded ({}); keeping the saved values", path,
                                            prefabs ? why : std::string("no project")));
            if (scene.create("", parent, e.guid) == kNoEntity)
                throw ParseError{std::format("line {}: entity {} appears twice", e.line, e.guid.toString())};
            scene.set(scene.find(e.guid), PrefabLink{path, Reader::guid(*sourceNode), e.guid});
            continue;
        }
        if (partNode && scene.find(e.guid) != kNoEntity) continue; // made by its instance above
        const EntityId id = scene.create("", parent, e.guid);
        if (id == kNoEntity) throw ParseError{std::format("line {}: entity {} appears twice", e.line, e.guid.toString())};
        if (partNode) { // its instance couldn't be rebuilt: keep the link
            const Guid instance = Reader::guid(*partNode);
            const PrefabLink* rootLink = scene.get<PrefabLink>(scene.find(instance));
            scene.set(id, PrefabLink{rootLink ? rootLink->prefab : std::string(), Reader::guid(*sourceNode), instance});
        }
    }

    // Pass 2: components (for instance entities: the overrides).
    ecs::World& world = scene.world();
    for (const EntityEntry& e : entries) {
        const EntityId id = scene.find(e.guid);
        for (usize i = 0; i < e.body.keys.size(); ++i) {
            const std::string& key = e.body.keys[i];
            const Node& v = e.body.items[i];
            if (key == "parent" || key == "prefab" || key == "part" || key == "source" || key == "removedParts") continue;
            if (key == "removedComponent") {
                if (v.kind != Node::Word) Reader::fail(v, "removedComponent: expected a component name");
                if (const TypeInfo* t = reflect::registry().find(v.text); t && t->isComponent())
                    t->component->remove(world, id);
                // An override saved before the prefab was converted to a Scripts list (D-095).
                if (const auto language = legacyScriptLanguage(v.text))
                    if (Scripts* list = scene.get<Scripts>(id))
                        std::erase_if(list->entries,
                                      [&](const ScriptEntry& s) { return s.id == legacyScriptId(*language); });
                continue;
            }
            const TypeInfo* t = reflect::registry().find(key);
            if (!t || !t->isComponent() || t->attributes.flag("Transient")) {
                r.warn(v, std::format("unknown component '{}' (skipped)", key));
                continue;
            }
            if (v.kind != Node::Block) Reader::fail(v, std::format("{}: expected {{ ... }}", key));
            if (const auto language = legacyScriptLanguage(key)) {
                // The same: its fields change the entry made from the prefab's component.
                if (Scripts* list = scene.get<Scripts>(id))
                    if (ScriptEntry* entry = findScript(*list, legacyScriptId(*language))) {
                        r.fields(*reflect::registry().find(reflect::typeId<ScriptEntry>()), entry, v);
                        continue;
                    }
            }
            void* c = t->component->get(world, id);
            if (!c) c = t->component->add(world, id);
            if (t->id == reflect::typeId<Scripts>()) r.scripts(*static_cast<Scripts*>(c), v);
            else r.fields(*t, c, v);
        }
    }
    return scene;
}

usize renameIn(const TypeInfo& type, void* object, std::string_view from, std::string_view to);

usize renameValue(const FieldInfo& f, const TypeDesc& t, void* v, std::string_view from, std::string_view to) {
    if (t.kind == Kind::String && f.attributes.has("Asset")) {
        std::string& s = *static_cast<std::string*>(v);
        if (s != from) return 0;
        s = to;
        return 1;
    }
    if (t.kind == Kind::Struct) {
        const TypeInfo* st = reflect::registry().find(t.type);
        return st ? renameIn(*st, v, from, to) : 0;
    }
    if (t.kind == Kind::Vector) {
        usize n = 0;
        for (usize i = 0; i < t.vector.size(v); ++i) n += renameValue(f, *t.element, t.vector.at(v, i), from, to);
        return n;
    }
    return 0;
}

usize renameIn(const TypeInfo& type, void* object, std::string_view from, std::string_view to) {
    usize n = 0;
    for (const FieldInfo& f : type.fields) n += renameValue(f, *f.type, f.get(object), from, to);
    return n;
}

} // namespace

std::string writeScene(const Scene& scene, const assets::AssetDatabase* assets, PrefabLibrary* prefabs) {
    registerReflection();
    std::optional<PrefabLibrary> local;
    if (!prefabs && assets) prefabs = &local.emplace(assets);
    return Writer(scene, assets, prefabs).run();
}

namespace {

// What every loaded scene goes through: old script components become the Scripts list (D-095), and every
// entry ends up with an id of its own.
void upgradeScripts(Scene& scene) {
    convertLegacyScripts(scene);
    for (const EntityId e : scene.all())
        if (Scripts* list = scene.get<Scripts>(e)) ensureScriptIds(*list);
}

} // namespace

std::optional<Scene> readScene(std::string_view text, std::string* error, const assets::AssetDatabase* assets,
                               std::vector<std::string>* warnings, PrefabLibrary* prefabs) {
    registerReflection();
    std::vector<std::string> localWarnings;
    std::vector<std::string>& w = warnings ? *warnings : localWarnings;
    try {
        std::vector<Token> tokens = tokenize(text);
        if (tokens.size() < 3 || tokens[0].text != "ayana-scene" || tokens[1].kind != Token::Word)
            throw ParseError{"not an Ayana scene file"};
        const std::string version = tokens[1].text;
        if (version == "1") {
            std::optional<Scene> old = readSceneV1(text, error);
            if (old) upgradeScripts(*old);
            return old;
        }
        if (version != std::to_string(kSceneFileVersion))
            throw ParseError{std::format("unsupported scene version {}", version)};
        std::optional<PrefabLibrary> local;
        if (!prefabs && assets) prefabs = &local.emplace(assets);
        Scene scene = readV2(std::move(tokens), assets, w, prefabs);
        upgradeScripts(scene);
        if (!warnings)
            for (const std::string& msg : localWarnings) log::warn("Scene: {}", msg);
        return scene;
    } catch (const ParseError& e) {
        if (error) *error = e.message;
        return std::nullopt;
    }
}

namespace {
bool isMap(const std::filesystem::path& path) {
    std::string e = path.extension().string();
    for (char& c : e)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return e.size() > 1 && assets::isMapFile(std::string_view(e).substr(1));
}
bool isSpine(const std::filesystem::path& path) { // the only .json files that are prefabs (D-378)
    const std::string e = path.extension().string();
    return e == ".json" || e == ".JSON";
}
} // namespace

bool saveSceneFile(const Scene& scene, const std::filesystem::path& path, std::string* error,
                   const assets::AssetDatabase* assets, PrefabLibrary* prefabs) {
    if (isMap(path)) { // it would be lost: only LDtk and Tiled write their files
        if (error) *error = path.filename().string() + " is a map: change it in the program it was made with";
        return false;
    }
    if (isSpine(path)) {
        if (error) *error = path.filename().string() + " is made in Spine: change it there";
        return false;
    }
    // Write to a temporary file and rename, so a failed save never truncates the scene.
    const std::filesystem::path tmp = path.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!f) {
            if (error) *error = "can't write " + tmp.string();
            return false;
        }
        f << writeScene(scene, assets, prefabs);
        if (!f) {
            if (error) *error = "write failed";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        if (error) *error = ec.message();
        return false;
    }
    return true;
}

std::optional<Scene> loadSceneFile(const std::filesystem::path& path, std::string* error,
                                   const assets::AssetDatabase* assets, std::vector<std::string>* warnings,
                                   PrefabLibrary* prefabs) {
    const LoadTime counted;
    if (isMap(path)) { // made in LDtk or Tiled (D-376)
        registerReflection();
        std::vector<std::string> own;
        std::optional<PrefabLibrary> local;
        if (!prefabs && assets) prefabs = &local.emplace(assets);
        std::optional<Scene> scene = importMap(path, error, assets, warnings ? *warnings : own, prefabs);
        for (const std::string& msg : own) log::warn("Map {}: {}", path.filename().string(), msg);
        return scene;
    }
    if (isSpine(path)) { // D-378
        registerReflection();
        std::vector<std::string> own;
        std::optional<Scene> scene = importSpine(path, error, assets, warnings ? *warnings : own);
        for (const std::string& msg : own) log::warn("{}: {}", path.filename().string(), msg);
        return scene;
    }
    const std::optional<std::string> text = readTextFile(path);
    if (!text) {
        if (error) *error = "can't open " + path.string();
        return std::nullopt;
    }
    return readScene(*text, error, assets, warnings, prefabs);
}

usize renameAssetReferences(const reflect::TypeInfo& type, void* object, std::string_view from, std::string_view to) {
    return renameIn(type, object, from, to);
}

usize renameAssetReferences(Scene& scene, std::string_view from, std::string_view to) {
    registerReflection();
    usize n = 0;
    ecs::World& world = scene.world();
    for (const TypeInfo* t : reflect::registry().components())
        for (const EntityId id : scene.all())
            if (void* c = t->component->get(world, id)) n += renameIn(*t, c, from, to);
    return n;
}

} // namespace ayana::scene
