#include "ayana/assets/MapFile.h"

#include <stb_image.h> // its zlib, which PNG files use too

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <set>
#include <stdexcept>

namespace ayana::assets {
namespace {

struct Broken : std::runtime_error {
    using std::runtime_error::runtime_error;
};
constexpr int kDeepest = 64;                // values in values
constexpr usize kMostCells = usize{1} << 24; // of a layer

// --- JSON, and XML in the same form ---

struct Value {
    enum class Kind : u8 { Null, Bool, Number, Text, List, Object } kind = Kind::Null;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;
    std::vector<std::string> keys; // of an Object's items

    const Value* find(std::string_view key) const {
        for (usize i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return &items[i];
        return nullptr;
    }
    const Value& operator[](std::string_view key) const {
        static const Value none;
        const Value* v = kind == Kind::Object ? find(key) : nullptr;
        return v ? *v : none;
    }
    void add(std::string key, Value v) {
        kind = Kind::Object;
        keys.push_back(std::move(key));
        items.push_back(std::move(v));
    }
    bool null() const { return kind == Kind::Null; }
    const std::vector<Value>& list() const {
        static const std::vector<Value> none;
        return kind == Kind::List ? items : none;
    }
    double num(double otherwise = 0.0) const { // XML's attributes are all text
        if (kind == Kind::Number || kind == Kind::Bool) return number;
        if (kind != Kind::Text || text.empty()) return otherwise;
        char* end = nullptr;
        const double v = std::strtod(text.c_str(), &end);
        return end != text.c_str() && std::isfinite(v) ? v : otherwise;
    }
    float real(double otherwise = 0.0) const { return static_cast<float>(std::clamp(num(otherwise), -1.0e7, 1.0e7)); }
    i32 integer(i32 otherwise = 0) const { return static_cast<i32>(std::clamp(num(otherwise), -1.0e9, 1.0e9)); }
    u32 bits() const { return static_cast<u32>(std::clamp(num(), 0.0, 4294967295.0)); }
    bool flag(bool otherwise = false) const {
        if (kind == Kind::Bool || kind == Kind::Number) return number != 0.0;
        return kind == Kind::Text ? text == "true" || text == "1" : otherwise;
    }
    std::string str() const { return kind == Kind::Text ? text : kind == Kind::Number ? std::format("{}", number) : std::string(); }
};
Value textValue(std::string s) {
    Value v;
    v.kind = Value::Kind::Text;
    v.text = std::move(s);
    return v;
}

void appendUtf8(std::string& out, u32 c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 63))};
    else if (c < 0x10000) out += {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 63)), static_cast<char>(0x80 | (c & 63))};
    else if (c < 0x110000)
        out += {static_cast<char>(0xF0 | (c >> 18)), static_cast<char>(0x80 | ((c >> 12) & 63)), static_cast<char>(0x80 | ((c >> 6) & 63)), static_cast<char>(0x80 | (c & 63))};
}

class Text {
public:
    explicit Text(std::string_view s) : m_s(s) {
        if (m_s.starts_with("\xEF\xBB\xBF")) m_s.remove_prefix(3);
    }

protected:
    [[noreturn]] void fail(std::string_view what) const {
        throw Broken(std::format("line {}: {}", 1 + std::count(m_s.begin(), m_s.begin() + static_cast<std::ptrdiff_t>(std::min(m_at, m_s.size())), '\n'), what));
    }
    char peek() const { return m_at < m_s.size() ? m_s[m_at] : '\0'; }
    void space() {
        while (m_at < m_s.size() && (m_s[m_at] == ' ' || m_s[m_at] == '\n' || m_s[m_at] == '\r' || m_s[m_at] == '\t')) ++m_at;
    }
    bool take(std::string_view what) {
        if (!m_s.substr(m_at).starts_with(what)) return false;
        m_at += what.size();
        return true;
    }
    std::string_view until(std::string_view end) {
        const usize at = m_s.find(end, m_at);
        if (at == std::string_view::npos) fail(std::format("'{}' is missing", end));
        const std::string_view out = m_s.substr(m_at, at - m_at);
        m_at = at + end.size();
        return out;
    }
    std::string_view m_s;
    usize m_at = 0;
};

class Json : Text {
public:
    using Text::Text;
    Value read() {
        Value v = value(0);
        space();
        if (m_at != m_s.size()) fail("there's more after its end");
        return v;
    }

private:
    Value value(int depth) {
        if (depth > kDeepest) fail("too many values inside each other");
        space();
        Value v;
        if (take("{")) {
            v.kind = Value::Kind::Object;
            space();
            if (take("}")) return v;
            do {
                space();
                std::string key = string();
                space();
                if (!take(":")) fail("':' is missing");
                v.add(std::move(key), value(depth + 1));
                space();
            } while (take(","));
            if (!take("}")) fail("'}' is missing");
        } else if (take("[")) {
            v.kind = Value::Kind::List;
            space();
            if (take("]")) return v;
            do {
                v.items.push_back(value(depth + 1));
                space();
            } while (take(","));
            if (!take("]")) fail("']' is missing");
        } else if (peek() == '"') {
            v = textValue(string());
        } else if (take("true")) {
            v.kind = Value::Kind::Bool;
            v.number = 1.0;
        } else if (take("false")) {
            v.kind = Value::Kind::Bool;
        } else if (!take("null")) {
            const usize from = m_at;
            while (m_at < m_s.size() && (std::string_view("+-.eE").find(m_s[m_at]) != std::string_view::npos || (m_s[m_at] >= '0' && m_s[m_at] <= '9'))) ++m_at;
            const std::string digits(m_s.substr(from, m_at - from));
            char* end = nullptr;
            v.kind = Value::Kind::Number;
            v.number = std::strtod(digits.c_str(), &end);
            if (digits.empty() || *end || !std::isfinite(v.number)) fail("a value is missing");
        }
        return v;
    }
    u32 hex() {
        u32 c = 0;
        const std::string_view digits = m_s.substr(std::min(m_at, m_s.size()), 4);
        if (digits.size() != 4 || std::from_chars(digits.data(), digits.data() + 4, c, 16).ptr != digits.data() + 4) fail("a letter's number is damaged");
        m_at += 4;
        return c;
    }
    std::string string() {
        if (!take("\"")) fail("'\"' is missing");
        std::string out;
        for (;;) {
            if (m_at >= m_s.size()) fail("a text has no end");
            const char c = m_s[m_at++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            const char e = peek();
            ++m_at;
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'b') out += '\b';
            else if (e == 'f') out += '\f';
            else if (e == 'u') {
                u32 u = hex();
                if (u >= 0xD800 && u < 0xDC00 && take("\\u")) u = 0x10000 + ((u - 0xD800) << 10) + ((hex() - 0xDC00) & 0x3FF);
                appendUtf8(out, u);
            } else out += e;
        }
    }
};

struct Element {
    std::string name, text;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<Element> children;
};

class Xml : Text {
public:
    using Text::Text;
    Element read() {
        misc();
        return element(0);
    }

private:
    void misc() { // before the first element: <?xml ...?>, comments and a document type
        for (;;) {
            space();
            if (take("<?")) until("?>");
            else if (take("<!--")) until("-->");
            else if (take("<!")) until(">");
            else return;
        }
    }
    static bool ends(char c) { return c == '\0' || c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '>' || c == '/' || c == '='; }
    std::string name() {
        const usize from = m_at;
        while (!ends(peek())) ++m_at;
        if (m_at == from) fail("a name is missing");
        return std::string(m_s.substr(from, m_at - from));
    }
    static std::string plain(std::string_view s) {
        std::string out;
        for (usize i = 0; i < s.size(); ++i) {
            const usize end = s[i] == '&' ? s.find(';', i) : std::string_view::npos;
            if (end == std::string_view::npos) {
                out += s[i];
                continue;
            }
            const std::string_view e = s.substr(i + 1, end - i - 1);
            if (e == "lt") out += '<';
            else if (e == "gt") out += '>';
            else if (e == "amp") out += '&';
            else if (e == "quot") out += '"';
            else if (e == "apos") out += '\'';
            else if (e.starts_with("#")) {
                const bool sixteen = e.size() > 1 && e[1] == 'x';
                u32 c = 0;
                std::from_chars(e.data() + (sixteen ? 2 : 1), e.data() + e.size(), c, sixteen ? 16 : 10);
                appendUtf8(out, c);
            }
            i = end;
        }
        return out;
    }
    Element element(int depth) {
        if (depth > kDeepest) fail("too many elements inside each other");
        if (!take("<")) fail("'<' is missing");
        Element e;
        e.name = name();
        for (;;) {
            space();
            if (take("/>")) return e;
            if (take(">")) break;
            std::string key = name();
            space();
            if (!take("=")) fail("'=' is missing");
            space();
            const char quote = peek();
            if (quote != '"' && quote != '\'') fail("a value has no quotes");
            ++m_at;
            e.attributes.emplace_back(std::move(key), plain(until(std::string_view(&quote, 1))));
        }
        for (;;) {
            const usize at = m_s.find('<', m_at);
            if (at == std::string_view::npos) fail(std::format("'</{}>' is missing", e.name));
            e.text += plain(m_s.substr(m_at, at - m_at));
            m_at = at;
            if (take("<!--")) until("-->");
            else if (take("<![CDATA[")) e.text += until("]]>");
            else if (take("<?")) until("?>");
            else if (take("</")) {
                if (name() != e.name) fail(std::format("'</{}>' is missing", e.name));
                space();
                if (!take(">")) fail("'>' is missing");
                return e;
            } else e.children.push_back(element(depth + 1));
        }
    }
};

// Tiled's XML as its JSON would say it.
Value tiledJson(const Element& e) {
    Value v;
    v.kind = Value::Kind::Object;
    for (const auto& [k, t] : e.attributes) v.add(k, textValue(t));
    std::map<std::string, Value> lists;
    const auto into = [&](const char* list, Value item) {
        lists[list].kind = Value::Kind::List;
        lists[list].items.push_back(std::move(item));
    };
    for (const Element& c : e.children) {
        if (c.name == "layer" || c.name == "objectgroup" || c.name == "imagelayer" || c.name == "group") {
            Value child = tiledJson(c);
            child.add("type", textValue(c.name == "layer" ? "tilelayer" : c.name));
            if (e.name == "tile") v.add("objectgroup", std::move(child));
            else into("layers", std::move(child));
        } else if (c.name == "tileset") {
            if (e.name == "template") v.add("tileset", tiledJson(c));
            else into("tilesets", tiledJson(c));
        } else if (c.name == "object") {
            if (e.name == "template") v.add("object", tiledJson(c));
            else into("objects", tiledJson(c));
        } else if (c.name == "tile" && e.name == "tileset") into("tiles", tiledJson(c));
        else if (c.name == "tile") into("data", [&] { // the oldest way: an element for each cell
            const Value t = tiledJson(c);
            return t["gid"].null() ? textValue("0") : t["gid"];
        }());
        else if (c.name == "properties")
            for (const Element& p : c.children) {
                Value one = tiledJson(p);
                if (one["value"].null()) one.add("value", textValue(p.text)); // a text of several lines
                into("properties", std::move(one));
            }
        else if (c.name == "data") {
            const Value data = tiledJson(c);
            for (const char* k : {"encoding", "compression"})
                if (!data[k].null()) v.add(k, data[k]);
            if (!data["chunks"].null()) {
                Value chunks = data["chunks"];
                for (Value& chunk : chunks.items)
                    for (const char* k : {"encoding", "compression"})
                        if (!data[k].null()) chunk.add(k, data[k]);
                v.add("chunks", std::move(chunks));
            } else v.add("data", data["data"].null() ? textValue(c.text) : data["data"]);
        } else if (c.name == "chunk") {
            Value chunk = tiledJson(c);
            if (chunk["data"].null()) chunk.add("data", textValue(c.text));
            into("chunks", std::move(chunk));
        } else if (c.name == "image") {
            for (const auto& [k, t] : c.attributes)
                v.add(k == "source" ? "image" : k == "width" ? "imagewidth" : k == "height" ? "imageheight" : "image_" + k, textValue(t));
        } else if (c.name == "ellipse" || c.name == "point" || c.name == "capsule") v.add(c.name, textValue("true"));
        else if (c.name == "tileoffset") v.add("tileoffset", tiledJson(c));
        else if (c.name == "text") v.add("text", textValue(c.text));
        else if (c.name == "polygon" || c.name == "polyline") {
            Value points;
            points.kind = Value::Kind::List;
            const std::string list = tiledJson(c)["points"].str();
            const char* at = list.c_str();
            while (*at) {
                char* end = nullptr;
                Value p;
                Value x, y;
                x.kind = y.kind = Value::Kind::Number;
                x.number = std::strtod(at, &end);
                if (end == at || *end != ',') break;
                at = end + 1;
                y.number = std::strtod(at, &end);
                if (end == at) break;
                at = end;
                while (*at == ' ' || *at == '\n' || *at == '\t' || *at == '\r') ++at;
                p.add("x", std::move(x));
                p.add("y", std::move(y));
                points.items.push_back(std::move(p));
            }
            v.add(c.name, std::move(points));
        }
    }
    for (auto& [k, list] : lists) v.add(k, std::move(list));
    return v;
}

// --- Tiled ---

std::string folderOf(const std::string& path) {
    const usize slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}
std::string joined(const std::string& folder, std::string path) {
    std::ranges::replace(path, '\\', '/');
    return std::filesystem::path(folder + path).lexically_normal().generic_string();
}

std::vector<u8> unpack(const std::string& text, std::string_view compression, usize wanted) {
    std::vector<u8> bytes;
    u32 bits = 0;
    int count = 0;
    for (const char c : text) {
        int v = -1;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        if (v < 0) continue; // spaces around it, and '=' at its end
        bits = (bits << 6) | static_cast<u32>(v);
        if ((count += 6) >= 8) bytes.push_back(static_cast<u8>(bits >> (count -= 8)));
    }
    if (compression.empty()) return bytes;
    if (compression != "zlib" && compression != "gzip")
        throw Broken(std::format("its tiles are packed with {}, which Ayana can't read: in Tiled, set the map's Tile Layer Format to CSV", compression));
    usize from = 0;
    if (compression == "gzip") { // its header; what's inside is the same
        if (bytes.size() < 18) throw Broken("its tiles are damaged");
        const u8 flags = bytes[3];
        from = 10;
        if (flags & 4) from += 2 + bytes[from] + usize{bytes[from + 1]} * 256;
        for (const u8 bit : {u8{8}, u8{16}})
            if (flags & bit) {
                while (from < bytes.size() && bytes[from]) ++from;
                ++from;
            }
        if (flags & 2) from += 2;
        if (from >= bytes.size()) throw Broken("its tiles are damaged");
    }
    std::vector<u8> out(wanted);
    auto* to = reinterpret_cast<char*>(out.data());
    const auto* in = reinterpret_cast<const char*>(bytes.data() + from);
    const int size = static_cast<int>(bytes.size() - from), room = static_cast<int>(out.size());
    const int got = compression == "gzip" ? stbi_zlib_decode_noheader_buffer(to, room, in, size) : stbi_zlib_decode_buffer(to, room, in, size);
    if (got < 0) throw Broken("its tiles are damaged");
    out.resize(static_cast<usize>(got));
    return out;
}

std::vector<MapProperty> tiledProperties(const Value& of) {
    std::vector<MapProperty> out;
    for (const Value& p : of["properties"].list()) {
        MapProperty made;
        made.name = p["name"].str();
        const std::string type = p["type"].str();
        const Value& v = p["value"];
        if (type == "int" || type == "float" || type == "object") {
            made.kind = MapProperty::Kind::Number;
            made.number = v.num();
        } else if (type == "bool") {
            made.kind = MapProperty::Kind::Bool;
            made.flag = v.flag();
        } else made.text = v.str();
        if (!made.name.empty()) out.push_back(std::move(made));
    }
    return out;
}
std::optional<bool> collision(const std::vector<MapProperty>& properties) {
    for (const MapProperty& p : properties)
        if (p.name == "collision" && p.kind == MapProperty::Kind::Bool) return p.flag;
    return std::nullopt;
}

class Tiled {
public:
    using Read = std::function<std::optional<std::string>(const std::string&)>;
    Tiled(MapFile& out, const Read& read) : m_out(out), m_read(read) {}

    static Value parse(const std::string& path, std::string_view text) {
        return path.ends_with("j") ? Json(text).read() : tiledJson(Xml(text).read()); // .tmj .tsj .tj, or .tmx .tsx .tx
    }

    void map(const Value& v) {
        const std::string turned = v["orientation"].str();
        if (turned == "isometric") m_out.shape = MapShape::Isometric;
        else if (turned == "staggered") m_out.shape = MapShape::Staggered;
        else if (turned == "hexagonal") m_out.shape = MapShape::Hexagonal;
        else if (turned != "orthogonal" && !turned.empty()) throw Broken(std::format("it's a map of a kind that can't be read: {}", turned));
        m_out.staggerX = v["staggeraxis"].str() == "x";
        m_out.staggerEven = v["staggerindex"].str() == "even";
        m_out.tileWidth = std::clamp(v["tilewidth"].integer(16), 1, 4096);
        m_out.tileHeight = std::clamp(v["tileheight"].integer(16), 1, 4096);
        if (m_out.shape == MapShape::Hexagonal) m_out.hexSide = std::clamp(v["hexsidelength"].integer(), 0, m_out.staggerX ? m_out.tileWidth : m_out.tileHeight);
        for (const Value& t : v["tilesets"].list()) tileset(t, "");
        std::ranges::stable_sort(m_sets, {}, &Set::first);
        m_out.levels.push_back({.id = "map"});
        Place place;
        place.solid = collision(tiledProperties(v));
        layers(v, place, 0);
    }

private:
    struct Shape {
        std::vector<MapObject> objects;
    };
    struct Set {
        u32 first = 1;
        i32 tiles = 0;
        std::string source;          // its own file
        i32 index = 0;               // in the map's tilesets
        std::map<i32, i32> pictures; // a collection of images: the tileset of each tile
        std::map<i32, Shape> shapes;
        std::set<i32> solid;
        math::vec2 offset{};
    };
    struct Place { // what the groups around a layer say
        std::string name;
        math::vec2 offset{}, scroll{1.0f, 1.0f};
        float opacity = 1.0f;
        bool visible = true;
        std::optional<bool> solid;
    };

    void warn(std::string what) {
        if (std::ranges::find(m_out.warnings, what) == m_out.warnings.end()) m_out.warnings.push_back(std::move(what));
    }

    void tileset(const Value& in, const std::string& folder) {
        Value read;
        const Value* v = &in;
        std::string from = folder, file;
        if (const std::string source = in["source"].str(); !source.empty()) {
            const std::string path = joined(folder, source);
            const std::optional<std::string> text = m_read(path);
            if (!text) return warn(std::format("its tileset {} can't be read", path));
            try {
                read = parse(path, *text);
            } catch (const Broken& e) {
                return warn(std::format("{}: {}", path, e.what()));
            }
            v = &read;
            from = folderOf(path);
            file = path;
        }
        Set s;
        s.source = file;
        s.first = in["firstgid"].null() ? 1 : in["firstgid"].bits();
        s.tiles = std::max(0, (*v)["tilecount"].integer());
        s.index = static_cast<i32>(m_out.tilesets.size());
        MapTileset t;
        t.tileWidth = std::clamp((*v)["tilewidth"].integer(16), 1, 65536);
        t.tileHeight = std::clamp((*v)["tileheight"].integer(16), 1, 65536);
        t.margin = std::clamp((*v)["margin"].integer(), 0, 4096);
        t.spacing = std::clamp((*v)["spacing"].integer(), 0, 4096);
        t.offset = {(*v)["tileoffset"]["x"].real(), (*v)["tileoffset"]["y"].real()};
        if (const std::string image = (*v)["image"].str(); !image.empty()) {
            t.image = joined(from, image);
            if (!(*v)["image_trans"].null() || !(*v)["transparentcolor"].null()) warn(std::format("the see-through color of {} is left out: make it see-through in the picture", t.image));
            t.imageSize = {(*v)["imagewidth"].real(), (*v)["imageheight"].real()};
            const auto fits = [&](float size, i32 tile) { return std::clamp((static_cast<i32>(size) - t.margin + t.spacing) / (tile + t.spacing), 1, 65536); };
            t.columns = (*v)["columns"].integer() > 0 ? std::min((*v)["columns"].integer(), 65536) : fits(t.imageSize.x, t.tileWidth);
            t.rows = fits(t.imageSize.y, t.tileHeight);
            m_out.tilesets.push_back(t);
        } else s.index = -1;
        for (const Value& tile : (*v)["tiles"].list()) {
            const i32 id = tile["id"].integer();
            s.tiles = std::max(s.tiles, id + 1);
            if (const std::string image = tile["image"].str(); !image.empty() && s.index < 0) {
                MapTileset one;
                one.image = joined(from, image);
                one.offset = t.offset;
                one.imageSize = {tile["imagewidth"].real(), tile["imageheight"].real()};
                one.tileWidth = std::max(1, static_cast<i32>(one.imageSize.x));
                one.tileHeight = std::max(1, static_cast<i32>(one.imageSize.y));
                s.pictures[id] = static_cast<i32>(m_out.tilesets.size());
                m_out.tilesets.push_back(one);
            }
            if (collision(tiledProperties(tile)).value_or(false)) s.solid.insert(id);
            const auto w = static_cast<float>(t.tileWidth), h = static_cast<float>(t.tileHeight);
            for (const Value& o : tile["objectgroup"]["objects"].list()) {
                const std::optional<MapObject> made = object(o, true);
                if (!made || made->shape == MapObject::Shape::Point || made->shape == MapObject::Shape::Line) continue;
                const bool whole = made->shape == MapObject::Shape::Rect && made->rotation == 0.0f && std::abs(made->position.x - w * 0.5f) < 0.51f &&
                                   std::abs(made->position.y - h * 0.5f) < 0.51f && made->size.x > w - 1.01f && made->size.y > h - 1.01f;
                if (whole) s.solid.insert(id);
                else s.shapes[id].objects.push_back(*made);
            }
        }
        m_sets.push_back(std::move(s));
    }

    const Set* setOf(u32 gid) const {
        const auto it = std::ranges::upper_bound(m_sets, gid, {}, &Set::first);
        return it == m_sets.begin() ? nullptr : &*std::prev(it);
    }
    // A tile's tileset and its number in it, from the map's number for it.
    struct Found {
        const Set* set;
        i32 id, tileset, tile;
    };
    std::optional<Found> find(u32 gid) {
        const bool hexagonal = m_out.shape == MapShape::Hexagonal; // its tiles turn by 60 and 120 degrees
        if (hexagonal && (gid & 0x30000000u)) warn("hexagonal tiles that are turned are left as they are in their picture");
        const i32 flags = (gid & 0x80000000u ? kTileFlipX : 0) | (gid & 0x40000000u ? kTileFlipY : 0) | (gid & 0x20000000u && !hexagonal ? kTileTurned : 0);
        const u32 plain = gid & 0x0FFFFFFFu;
        const Set* s = plain ? setOf(plain) : nullptr;
        if (!s) {
            if (plain) warn("some tiles are of a tileset that's missing");
            return std::nullopt;
        }
        const i32 id = static_cast<i32>(plain - s->first);
        if (s->index >= 0) return Found{s, id, s->index, id | flags};
        const auto it = s->pictures.find(id);
        if (it == s->pictures.end()) return std::nullopt;
        return Found{s, id, it->second, flags};
    }

    void cells(MapLayer& layer, const Value& data, const Value& of, i32 x0, i32 y0, i32 width, i32 height) {
        if (width <= 0 || height <= 0) return;
        const usize count = static_cast<usize>(width) * static_cast<usize>(height);
        if (count > kMostCells) throw Broken(std::format("layer '{}' is too large", layer.name));
        const auto put = [&](usize i, u32 gid) {
            const std::optional<Found> f = gid ? find(gid) : std::nullopt;
            if (!f) return;
            const i32 x = x0 + static_cast<i32>(i % static_cast<usize>(width)), y = y0 + static_cast<i32>(i / static_cast<usize>(width));
            layer.cells.push_back({x, y, f->tileset, f->tile});
            if (f->set->solid.contains(f->id)) layer.solidCells.push_back({x, y});
            const auto shape = f->set->shapes.find(f->id);
            if (shape == f->set->shapes.end() || m_shapes.objects.size() >= 20000) return;
            if (f->tile & ~kTileIndex) return warn("collision shapes of mirrored and turned tiles are left out");
            for (MapObject o : shape->second.objects) {
                o.id = std::format("{}:{}:{}:{}", layer.id, x, y, o.id);
                o.name = "Shape";
                o.kind.clear();
                // They're drawn on the tile's picture, which stands on the bottom of its cell.
                const MapTileset& set = m_out.tilesets[static_cast<usize>(f->tileset)];
                o.position = o.position + m_out.cellCorner(x, y) + set.offset + math::vec2{0.0f, static_cast<float>(layer.cellHeight - set.tileHeight)};
                m_shapes.objects.push_back(std::move(o));
            }
        };
        if (data.kind == Value::Kind::List) {
            for (usize i = 0; i < std::min(count, data.items.size()); ++i) put(i, data.items[i].bits());
        } else if (of["encoding"].str() == "base64") {
            const std::vector<u8> bytes = unpack(data.text, of["compression"].str(), count * 4);
            for (usize i = 0; i < std::min(count, bytes.size() / 4); ++i)
                put(i, bytes[i * 4] | (u32{bytes[i * 4 + 1]} << 8) | (u32{bytes[i * 4 + 2]} << 16) | (u32{bytes[i * 4 + 3]} << 24));
        } else {
            const char* at = data.text.data();
            const char* end = at + data.text.size();
            for (usize i = 0; i < count && at < end; ++i) {
                while (at < end && (*at < '0' || *at > '9')) ++at;
                u32 gid = 0;
                at = std::from_chars(at, end, gid).ptr;
                put(i, gid);
            }
        }
    }

    std::optional<MapObject> object(const Value& in, bool onTile = false) { // or in the map
        Value merged;
        const Value* v = &in;
        if (const std::string path = in["template"].str(); !path.empty()) { // what it doesn't say itself, its template does
            const std::optional<std::string> text = m_read(joined("", path));
            Value model;
            if (text) {
                try {
                    model = parse(path, *text);
                } catch (const Broken&) {
                }
            }
            if (model.null()) {
                warn(std::format("its template {} can't be read", path));
                return std::nullopt;
            }
            merged = in;
            const Value& object = model["object"];
            for (usize i = 0; i < object.keys.size(); ++i) {
                if (!in[object.keys[i]].null()) continue;
                Value value = object.items[i];
                if (object.keys[i] == "gid") { // counted from its own first number for the tileset
                    const std::string source = joined(folderOf(joined("", path)), model["tileset"]["source"].str());
                    const auto set = std::ranges::find(m_sets, source, &Set::source);
                    const u32 gid = value.bits(), first = std::max(1u, model["tileset"]["firstgid"].bits());
                    if (set == m_sets.end() || (gid & 0x0FFFFFFFu) < first) {
                        warn(std::format("the picture of {} is left out: the map doesn't use its tileset", path));
                        continue;
                    }
                    value.kind = Value::Kind::Number;
                    value.number = gid - first + set->first;
                }
                merged.add(object.keys[i], std::move(value));
            }
            v = &merged;
        }
        MapObject o;
        o.id = (*v)["id"].str();
        o.name = (*v)["name"].str();
        o.kind = (*v)["type"].str().empty() ? (*v)["class"].str() : (*v)["type"].str(); // Tiled 1.9 said class
        o.size = {std::max(0.0f, (*v)["width"].real()), std::max(0.0f, (*v)["height"].real())};
        o.rotation = (*v)["rotation"].real();
        o.visible = (*v)["visible"].flag(true);
        o.properties = tiledProperties(*v);
        const math::vec2 at{(*v)["x"].real(), (*v)["y"].real()};
        math::vec2 middle = o.size * 0.5f; // from `at`, before it turns
        if (!(*v)["gid"].null()) {
            const std::optional<Found> f = find((*v)["gid"].bits());
            if (!f) return std::nullopt;
            o.shape = MapObject::Shape::Tile;
            o.tileset = f->tileset;
            o.tile = f->tile;
            middle.y = -middle.y; // placed by its bottom left, and on an isometric map by the middle of its bottom
            if (m_out.shape == MapShape::Isometric) middle.x = 0.0f;
        } else if ((*v)["point"].flag()) o.shape = MapObject::Shape::Point;
        else if ((*v)["ellipse"].flag()) o.shape = MapObject::Shape::Ellipse;
        else
            for (const char* k : {"polygon", "polyline"})
                if (!(*v)[k].null()) {
                    o.shape = k[4] == 'g' ? MapObject::Shape::Polygon : MapObject::Shape::Line;
                    for (const Value& p : (*v)[k].list()) o.points.push_back({p["x"].real(), p["y"].real()});
                    middle = {};
                }
        const float turn = o.rotation * math::kPi / 180.0f, c = std::cos(turn), s = std::sin(turn);
        const math::vec2 turned{middle.x * c - middle.y * s, middle.x * s + middle.y * c};
        o.position = at + turned;
        if (m_out.shape == MapShape::Isometric && !onTile) isometric(o, at, turned, c, s);
        return o;
    }

    // An isometric map's objects lie on its ground, so their places and shapes are slanted as its cells are.
    void isometric(MapObject& o, math::vec2 at, math::vec2 middle, float c, float s) const {
        const float w = static_cast<float>(m_out.tileWidth), h = static_cast<float>(m_out.tileHeight);
        const auto slant = [&](math::vec2 p) { return math::vec2{(p.x - p.y) / h * w * 0.5f, (p.x + p.y) * 0.5f}; };
        if (o.shape == MapObject::Shape::Tile) { // a picture stands up
            o.position = slant(at) + middle;
            return;
        }
        o.position = slant(o.position);
        if (o.shape == MapObject::Shape::Point) return;
        const math::vec2 half = o.size * 0.5f;
        if (o.shape == MapObject::Shape::Rect) {
            if (half.x <= 0.0f || half.y <= 0.0f) return;
            o.points = {{-half.x, -half.y}, {half.x, -half.y}, half, {-half.x, half.y}};
        } else if (o.shape == MapObject::Shape::Ellipse)
            for (int i = 0; i < 16; ++i) {
                const float a = static_cast<float>(i) * math::kPi / 8.0f;
                o.points.push_back({half.x * std::cos(a), half.y * std::sin(a)});
            }
        for (math::vec2& p : o.points) p = slant({p.x * c - p.y * s, p.x * s + p.y * c});
        if (o.shape != MapObject::Shape::Line) o.shape = MapObject::Shape::Polygon;
        o.rotation = 0.0f;
    }

    void layers(const Value& in, const Place& around, int depth) {
        if (depth > kDeepest) return;
        for (const Value& v : in["layers"].list()) {
            const std::string type = v["type"].str();
            const std::vector<MapProperty> properties = tiledProperties(v);
            Place here = around;
            here.name = v["name"].str();
            here.offset = around.offset + math::vec2{v["offsetx"].real(), v["offsety"].real()};
            here.scroll = {around.scroll.x * v["parallaxx"].real(1.0), around.scroll.y * v["parallaxy"].real(1.0)};
            here.visible = around.visible && v["visible"].flag(true);
            here.opacity = around.opacity * std::clamp(v["opacity"].real(1.0), 0.0f, 1.0f);
            if (const std::optional<bool> solid = collision(properties)) here.solid = solid;
            if (type == "group") {
                layers(v, here, depth + 1);
                continue;
            }
            MapLayer layer;
            layer.id = v["id"].null() ? std::format("n{}", m_out.levels.back().layers.size()) : v["id"].str();
            layer.name = here.name.empty() ? "Layer" : here.name;
            layer.visible = here.visible;
            layer.opacity = here.opacity;
            layer.offset = here.offset;
            layer.scroll = here.scroll;
            layer.solid = here.solid;
            layer.cellWidth = m_out.tileWidth;
            layer.cellHeight = m_out.tileHeight;
            m_shapes = {.id = layer.id + "s", .name = layer.name + " Shapes", .kind = MapLayer::Kind::Objects, .offset = layer.offset, .solid = true};
            if (type == "tilelayer") {
                if (!v["chunks"].null())
                    for (const Value& c : v["chunks"].list())
                        cells(layer, c["data"], c["encoding"].null() ? v : c, c["x"].integer(), c["y"].integer(), c["width"].integer(), c["height"].integer());
                else cells(layer, v["data"], v, 0, 0, v["width"].integer(), v["height"].integer());
            } else if (type == "objectgroup") {
                layer.kind = MapLayer::Kind::Objects;
                for (const Value& o : v["objects"].list())
                    if (std::optional<MapObject> made = object(o)) layer.objects.push_back(std::move(*made));
            } else if (type == "imagelayer") {
                layer.kind = MapLayer::Kind::Image;
                if (v["image"].str().empty()) continue;
                layer.image = joined("", v["image"].str());
                layer.imageSize = {v["imagewidth"].real(), v["imageheight"].real()};
            } else continue;
            m_out.levels.back().layers.push_back(std::move(layer));
            if (!m_shapes.objects.empty()) m_out.levels.back().layers.push_back(std::move(m_shapes));
        }
    }

    MapFile& m_out;
    const Read& m_read;
    std::vector<Set> m_sets;
    MapLayer m_shapes; // the collision shapes of the layer's tiles
};

// --- LDtk ---

class Ldtk {
public:
    using Read = Tiled::Read;
    Ldtk(MapFile& out, const Read& read) : m_out(out), m_read(read) {}

    void project(const Value& v) {
        if (v["defs"].null()) throw Broken("it has no definitions: is it an LDtk project?");
        m_out.ldtk = true;
        m_out.tileWidth = m_out.tileHeight = std::clamp(v["defaultGridSize"].integer(16), 1, 4096);
        for (const Value& t : v["defs"]["tilesets"].list()) {
            MapTileset made;
            const i32 size = std::clamp(t["tileGridSize"].integer(16), 1, 4096);
            made.tileWidth = made.tileHeight = size;
            made.margin = std::clamp(t["padding"].integer(), 0, 4096);
            made.spacing = std::clamp(t["spacing"].integer(), 0, 4096);
            made.imageSize = {t["pxWid"].real(), t["pxHei"].real()};
            const auto fits = [&](float all) { return std::clamp((static_cast<i32>(all) - made.margin * 2 + made.spacing) / (size + made.spacing), 1, 65536); };
            made.columns = fits(made.imageSize.x);
            made.rows = fits(made.imageSize.y);
            if (!t["relPath"].str().empty()) made.image = joined("", t["relPath"].str());
            m_sets[t["uid"].integer()] = static_cast<i32>(m_out.tilesets.size());
            m_out.tilesets.push_back(std::move(made));
        }
        for (const Value& l : v["defs"]["layers"].list()) {
            m_scroll[l["uid"].integer()] = {1.0f - l["parallaxFactorX"].real(), 1.0f - l["parallaxFactorY"].real()};
            for (const Value& n : l["intGridValues"].list()) m_out.valueNames[l["identifier"].str()][n["value"].integer()] = n["identifier"].str();
        }
        float across = 0.0f; // worlds are put side by side
        const auto world = [&](const Value& w) {
            const std::string layout = w["worldLayout"].str();
            float at = 0.0f, widest = 0.0f;
            for (const Value& l : w["levels"].list()) {
                math::vec2 where{l["worldX"].real(), l["worldY"].real()};
                const math::vec2 size{l["pxWid"].real(), l["pxHei"].real()};
                if (layout == "LinearHorizontal" || layout == "LinearVertical") {
                    where = layout == "LinearVertical" ? math::vec2{0.0f, at} : math::vec2{at, 0.0f};
                    at += layout == "LinearVertical" ? size.y : size.x;
                }
                widest = std::max(widest, where.x + size.x);
                level(l, {where.x + across, where.y});
            }
            across += widest + static_cast<float>(m_out.tileWidth * 8);
        };
        if (!v["worlds"].list().empty())
            for (const Value& w : v["worlds"].list()) world(w);
        else world(v);
    }

private:
    void warn(std::string what) {
        if (std::ranges::find(m_out.warnings, what) == m_out.warnings.end()) m_out.warnings.push_back(std::move(what));
    }

    void level(const Value& in, math::vec2 where) {
        Value read;
        const Value* v = &in;
        if (in["layerInstances"].null()) { // saved in a file of its own
            const std::string path = in["externalRelPath"].str();
            if (path.empty()) return;
            const std::optional<std::string> text = m_read(joined("", path));
            if (!text) return warn(std::format("its level {} can't be read", path));
            try {
                read = Json(*text).read();
            } catch (const Broken& e) {
                return warn(std::format("{}: {}", path, e.what()));
            }
            v = &read;
        }
        MapLevel level{.id = (*v)["iid"].str(), .name = (*v)["identifier"].str(), .position = where, .shown = in["worldDepth"].integer() == 0};
        for (auto it = (*v)["layerInstances"].list().rbegin(); it != (*v)["layerInstances"].list().rend(); ++it) { // its first is the front
            const Value& l = *it;
            MapLayer layer;
            layer.id = l["iid"].str();
            layer.name = l["__identifier"].str();
            layer.visible = l["visible"].flag(true);
            layer.offset = {l["__pxTotalOffsetX"].real(), l["__pxTotalOffsetY"].real()};
            if (const auto s = m_scroll.find(l["layerDefUid"].integer()); s != m_scroll.end()) layer.scroll = s->second;
            const i32 grid = std::clamp(l["__gridSize"].integer(16), 1, 4096), wide = l["__cWid"].integer();
            layer.cellWidth = layer.cellHeight = grid;
            layer.opacity = std::clamp(l["__opacity"].real(1.0), 0.0f, 1.0f);
            if (l["__type"].str() == "Entities") {
                layer.kind = MapLayer::Kind::Objects;
                for (const Value& e : l["entityInstances"].list()) layer.objects.push_back(entity(e));
            } else {
                const std::vector<Value>& values = l["intGridCsv"].list();
                if (wide > 0)
                    for (usize i = 0; i < std::min(values.size(), kMostCells); ++i)
                        if (const i32 value = values[i].integer()) layer.values[value].push_back({static_cast<i32>(i) % wide, static_cast<i32>(i) / wide});
                const Value& own = l["overrideTilesetUid"]; // the level's, instead of the layer's
                const auto set = m_sets.find(own.null() ? l["__tilesetDefUid"].integer(-1) : own.integer());
                if (set != m_sets.end())
                    for (const char* list : {"autoLayerTiles", "gridTiles"})
                        for (const Value& t : l[list].list()) tile(layer, t, set->second, grid);
            }
            level.layers.push_back(std::move(layer));
            for (auto& [at, moved] : m_between) level.layers.push_back(std::move(moved));
            m_between.clear();
        }
        m_out.levels.push_back(std::move(level));
    }

    static math::vec2 pair(const Value& v) { return v.list().size() == 2 ? math::vec2{v.items[0].real(), v.items[1].real()} : math::vec2{}; }
    i32 tileAt(i32 tileset, math::vec2 src) const {
        const MapTileset& s = m_out.tilesets[static_cast<usize>(tileset)];
        const auto cell = [&](float px, i32 size, i32 most) { return std::clamp((static_cast<i32>(px) - s.margin) / (size + s.spacing), 0, most - 1); };
        return cell(src.y, s.tileHeight, s.rows) * s.columns + cell(src.x, s.tileWidth, s.columns);
    }

    void tile(MapLayer& layer, const Value& t, i32 tileset, i32 grid) {
        const math::vec2 px = pair(t["px"]);
        const i32 flags = t["f"].integer();
        const float x = px.x / static_cast<float>(grid), y = px.y / static_cast<float>(grid);
        MapLayer* to = &layer;
        if (const std::pair at{static_cast<i32>(px.x) - static_cast<i32>(std::floor(x)) * grid, static_cast<i32>(px.y) - static_cast<i32>(std::floor(y)) * grid}; at.first || at.second) {
            to = &m_between[at]; // it's between two cells: a layer that's moved as much, on top
            if (to->cells.empty()) {
                *to = {.id = std::format("{}+{},{}", layer.id, at.first, at.second), .name = layer.name + " Between", .visible = layer.visible, .opacity = layer.opacity,
                       .offset = layer.offset + math::vec2{static_cast<float>(at.first), static_cast<float>(at.second)}, .scroll = layer.scroll,
                       .cellWidth = grid, .cellHeight = grid, .solid = false};
            }
        }
        to->cells.push_back({static_cast<i32>(std::floor(x)), static_cast<i32>(std::floor(y)), tileset,
                               tileAt(tileset, pair(t["src"])) | (flags & 1 ? kTileFlipX : 0) | (flags & 2 ? kTileFlipY : 0)});
    }

    MapObject entity(const Value& e) {
        MapObject o;
        o.id = e["iid"].str();
        o.name = o.kind = e["__identifier"].str();
        o.size = {std::max(0.0f, e["width"].real()), std::max(0.0f, e["height"].real())};
        const math::vec2 pivot = pair(e["__pivot"]);
        o.position = pair(e["px"]) + math::vec2{(0.5f - pivot.x) * o.size.x, (0.5f - pivot.y) * o.size.y};
        if (const Value& t = e["__tile"]; !t.null())
            if (const auto set = m_sets.find(t["tilesetUid"].integer(-1)); set != m_sets.end()) {
                const MapTileset& s = m_out.tilesets[static_cast<usize>(set->second)];
                if (t["w"].integer() == s.tileWidth && t["h"].integer() == s.tileHeight) {
                    o.tileset = set->second;
                    o.tile = tileAt(set->second, {t["x"].real(), t["y"].real()});
                } else warn("the pictures of entities that are more than one tile are left out");
            }
        for (const Value& f : e["fieldInstances"].list()) {
            const Value& v = f["__value"];
            MapProperty p;
            p.name = f["__identifier"].str();
            if (v.kind == Value::Kind::Number) {
                p.kind = MapProperty::Kind::Number;
                p.number = v.number;
            } else if (v.kind == Value::Kind::Bool) {
                p.kind = MapProperty::Kind::Bool;
                p.flag = v.flag();
            } else if (v.kind == Value::Kind::Text) p.text = v.text;
            else continue; // nothing set, or a list
            o.properties.push_back(std::move(p));
        }
        return o;
    }

    MapFile& m_out;
    const Read& m_read;
    std::map<i32, i32> m_sets; // by uid
    std::map<i32, math::vec2> m_scroll;
    std::map<std::pair<i32, i32>, MapLayer> m_between; // the layer's tiles that aren't in a cell, by how far off they are
};

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}

} // namespace

bool isMapFile(std::string_view e) { return e == "ldtk" || e == "tmx" || e == "tmj"; }
bool isMapPartFile(std::string_view e) { return e == "ldtkl" || e == "tsx" || e == "tsj" || e == "tx" || e == "tj"; }

math::vec2 MapFile::cellCorner(i32 x, i32 y) const {
    const float w = static_cast<float>(tileWidth), h = static_cast<float>(tileHeight), side = static_cast<float>(hexSide);
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    if (shape == MapShape::Orthogonal) return {fx * w, fy * h};
    if (shape == MapShape::Isometric) return {(fx - fy - 1.0f) * w * 0.5f, (fx + fy) * h * 0.5f};
    const bool moved = (((staggerX ? x : y) & 1) != 0) != staggerEven;
    if (staggerX) return {fx * (w + side) * 0.5f, (fy + (moved ? 0.5f : 0.0f)) * h};
    return {(fx + (moved ? 0.5f : 0.0f)) * w, fy * (h + side) * 0.5f};
}

std::optional<MapFile> readMapFile(std::string_view text, std::string_view extension, const std::function<std::optional<std::string>(const std::string&)>& read,
                                   std::string* error) {
    MapFile out;
    try {
        if (extension == "ldtk") Ldtk(out, read).project(Json(text).read());
        else Tiled(out, read).map(Tiled::parse(std::string(extension), text));
    } catch (const Broken& e) {
        if (error) *error = e.what();
        return std::nullopt;
    }
    return out;
}

bool MapImport::isSolid(std::string_view name) const {
    const std::string wanted = lower(name), all = lower(solid);
    for (usize from = 0; from <= all.size();) {
        const usize comma = std::min(all.find(',', from), all.size());
        std::string_view one = std::string_view(all).substr(from, comma - from);
        while (one.starts_with(' ')) one.remove_prefix(1);
        while (one.ends_with(' ')) one.remove_suffix(1);
        if (!one.empty() && one == wanted) return true;
        from = comma + 1;
    }
    return false;
}

} // namespace ayana::assets
