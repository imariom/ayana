#pragma once

// A small reader of JSON (and the start of other text formats), for files that packaged games read too: the JSON library is
// the editor's alone (D-043, D-376). It takes any text: what's damaged throws Broken with the line.

#include "ayana/core/Types.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets::text {

struct Broken : std::runtime_error {
    using std::runtime_error::runtime_error;
};
inline constexpr int kDeepest = 64;                // values in values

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
inline Value textValue(std::string s) {
    Value v;
    v.kind = Value::Kind::Text;
    v.text = std::move(s);
    return v;
}

inline void appendUtf8(std::string& out, u32 c) {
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

} // namespace ayana::assets::text
