#include "Json.h"

#include <cmath>
#include <cstdlib>
#include <format>

namespace ayana::scripting::json {

const Value* Value::field(std::string_view name) const {
    for (const auto& [k, v] : fields)
        if (k == name) return &v;
    return nullptr;
}

namespace {

struct Reader {
    std::string_view s;
    usize i = 0;
    std::string error;

    bool fail(std::string_view what) {
        if (!error.empty()) return false;
        int line = 1, column = 1;
        for (usize k = 0; k < i && k < s.size(); ++k) {
            if (s[k] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }
        error = std::format("line {}, column {}: {}", line, column, what);
        return false;
    }
    void skip() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool literal(std::string_view word) {
        if (s.substr(i, word.size()) != word) return false;
        i += word.size();
        return true;
    }
    static int hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    bool hex4(u32& out) {
        if (i + 4 > s.size()) return fail("a \\u escape needs 4 hex digits");
        out = 0;
        for (int k = 0; k < 4; ++k) {
            const int h = hex(s[i + static_cast<usize>(k)]);
            if (h < 0) return fail("a \\u escape needs 4 hex digits");
            out = out * 16 + static_cast<u32>(h);
        }
        i += 4;
        return true;
    }
    static void utf8(std::string& out, u32 c) {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    bool string(std::string& out) {
        ++i; // the opening quote
        while (true) {
            if (i >= s.size()) return fail("a string isn't closed");
            const char c = s[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("a control character in a string (escape it)");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= s.size()) return fail("a string isn't closed");
            switch (s[i++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                u32 c1 = 0;
                if (!hex4(c1)) return false;
                if (c1 >= 0xD800 && c1 < 0xDC00) { // a surrogate pair
                    u32 c2 = 0;
                    if (!literal("\\u") || !hex4(c2) || c2 < 0xDC00 || c2 >= 0xE000)
                        return fail("a lone UTF-16 surrogate in a \\u escape");
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                }
                utf8(out, c1);
                break;
            }
            default: --i; return fail("an unknown escape in a string");
            }
        }
    }
    bool number(double& out) {
        const usize start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("expected a value");
        if (s[i] == '0') ++i;
        else
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("a digit must follow the decimal point");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("a digit must follow the exponent");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        const std::string digits(s.substr(start, i - start));
        out = std::strtod(digits.c_str(), nullptr);
        if (!std::isfinite(out)) return fail("a number too large");
        return true;
    }
    bool value(Value& v, int depth) {
        if (depth > kMaxDepth) return fail("nested too deep");
        skip();
        if (i >= s.size()) return fail("expected a value");
        const char c = s[i];
        if (c == '{') {
            v.kind = Value::Kind::Object;
            ++i;
            skip();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            while (true) {
                skip();
                if (i >= s.size() || s[i] != '"') return fail("expected a name in quotes");
                std::string key;
                if (!string(key)) return false;
                skip();
                if (i >= s.size() || s[i] != ':') return fail("expected ':'");
                ++i;
                Value item;
                if (!value(item, depth + 1)) return false;
                v.fields.emplace_back(std::move(key), std::move(item));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v.kind = Value::Kind::Array;
            ++i;
            skip();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            while (true) {
                Value item;
                if (!value(item, depth + 1)) return false;
                v.items.push_back(std::move(item));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            v.kind = Value::Kind::String;
            return string(v.text);
        }
        if (literal("true")) {
            v.kind = Value::Kind::Bool;
            v.boolean = true;
            return true;
        }
        if (literal("false")) {
            v.kind = Value::Kind::Bool;
            return true;
        }
        if (literal("null")) return true;
        v.kind = Value::Kind::Number;
        return number(v.number);
    }
};

void writeValue(std::string& out, const Value& v, bool pretty, int indent) {
    const auto newline = [&](int level) {
        if (!pretty) return;
        out += '\n';
        out.append(static_cast<usize>(level) * 2, ' ');
    };
    switch (v.kind) {
    case Value::Kind::Null: out += "null"; return;
    case Value::Kind::Bool: out += v.boolean ? "true" : "false"; return;
    case Value::Kind::Number: appendNumber(out, v.number); return;
    case Value::Kind::String: appendString(out, v.text); return;
    case Value::Kind::Array:
        out += '[';
        for (usize k = 0; k < v.items.size(); ++k) {
            if (k) out += pretty ? "," : ", ";
            newline(indent + 1);
            writeValue(out, v.items[k], pretty, indent + 1);
        }
        if (!v.items.empty()) newline(indent);
        out += ']';
        return;
    case Value::Kind::Object:
        out += '{';
        for (usize k = 0; k < v.fields.size(); ++k) {
            if (k) out += pretty ? "," : ", ";
            newline(indent + 1);
            appendString(out, v.fields[k].first);
            out += ": ";
            writeValue(out, v.fields[k].second, pretty, indent + 1);
        }
        if (!v.fields.empty()) newline(indent);
        out += '}';
        return;
    }
}

} // namespace

std::optional<Value> parse(std::string_view text, std::string& error) {
    Reader r{text};
    Value v;
    if (!r.value(v, 0)) {
        error = r.error;
        return std::nullopt;
    }
    r.skip();
    if (r.i != text.size()) {
        r.fail("more text after the value");
        error = r.error;
        return std::nullopt;
    }
    return v;
}

void appendString(std::string& out, std::string_view s) {
    out += '"';
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) out += std::format("\\u{:04x}", static_cast<int>(c));
            else out += c;
        }
    }
    out += '"';
}

void appendNumber(std::string& out, double v) {
    if (!std::isfinite(v)) out += "null";
    else if (v == std::floor(v) && std::abs(v) < 1e15) out += std::format("{}", static_cast<i64>(v));
    else out += std::format("{}", v); // the shortest text that reads back as the same double
}

std::string write(const Value& v, bool pretty) {
    std::string out;
    writeValue(out, v, pretty, 0);
    return out;
}

} // namespace ayana::scripting::json
