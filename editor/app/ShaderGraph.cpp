#include "ShaderGraph.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <utility>

namespace ayana::editor {

namespace {

using Kind = ShaderNodeKind;
using Holds = Kind::Holds;
using math::vec4;
using Node = ShaderGraph::Node;
using Link = ShaderGraph::Link;

constexpr std::string_view kMark = "//#";
constexpr const char* kUv = "$uv"; // where in the picture, in either stage

const std::vector<Kind>& kinds() {
    static const std::vector<Kind> all = [] {
        const Kind::Input a{"A", 0}, b{"B", 0}, x{"In", 0}, uv{"UV", 2, {}, kUv};
        const auto one = [](Kind::Input i, float v) {
            i.value = {v, v, v, v};
            return i;
        };
        std::vector<Kind> k{
            // The two that end a graph.
            {ShaderGraph::kSurface, "Surface", "Output", "What's drawn. What nothing is connected to stays as the material has it",
             {{"Color", 3, {}, nullptr, true, true}, {"Alpha", 1, {}, nullptr, false, true}, {"Glow", 3, {}, nullptr, true, true}, {"Metallic", 1, {}, nullptr, false, true},
              {"Roughness", 1, {}, nullptr, false, true}, {"Occlusion", 1, {}, nullptr, false, true}, {"Normal", 3, {}, nullptr, false, true}}, {}},
            {ShaderGraph::kCorners, "Move Corners", "Output", "Moves the corners of a sprite or mesh, in the world", {{"By", 3, {}, nullptr, false, true}}, {}},

            // What a material can set.
            {"number", "Number Setting", "Settings", "A number the material sets, in the Inspector", {}, {{"Value", 1, "$S"}}, Holds::NumberSetting, false, true},
            {"color", "Color Setting", "Settings", "A color the material sets", {}, {{"Color", 3, "$S"}}, Holds::ColorSetting, false, true},
            {"vector", "Vector Setting", "Settings", "Up to four numbers the material sets", {}, {{"Vector", 4, "$S"}}, Holds::VectorSetting, false, true},
            {"toggle", "Toggle Setting", "Settings", "On is 1, off is 0", {}, {{"Value", 1, "($S ? 1.0 : 0.0)"}}, Holds::Toggle, false, true},
            {"texture", "Texture Setting", "Settings", "A picture the material sets, read at UV", {uv}, {{"Color", 3, "read($S, $0).rgb"}, {"Alpha", 1, "read($S, $0).a"}, {"Red", 1, "read($S, $0).r"}},
             Holds::Texture, true},

            // What's being drawn.
            {"uv", "UV", "Drawn Thing", "Where in the picture: 0 to 1 across, and down", {}, {{"UV", 2, "s.uv", "v.uv"}}, Holds::Nothing, false, true},
            {"picture", "Own Picture", "Drawn Thing", "The sprite's picture, or the mesh's color texture, read at another place", {uv}, {{"Color", 3, "image($0).rgb"}, {"Alpha", 1, "image($0).a"}},
             Holds::Nothing, true},
            {"own", "Own Look", "Drawn Thing", "How it would be drawn without this graph", {},
             {{"Color", 3, "s.color"}, {"Alpha", 1, "s.alpha"}, {"Glow", 3, "s.emissive"}, {"Metallic", 1, "s.metallic"}, {"Roughness", 1, "s.roughness"}}, Holds::Nothing, true},
            {"tint", "Object Color", "Drawn Thing", "The object's own color", {}, {{"Color", 3, "s.tint.rgb", "v.color.rgb"}, {"Alpha", 1, "s.tint.a", "v.color.a"}}, Holds::Nothing, false, true},
            {"position", "Position", "Drawn Thing", "Where in the world", {}, {{"Position", 3, "s.worldPos", "v.position"}}, Holds::Nothing, false, true},
            {"center", "Object Position", "Drawn Thing", "The object's own place in the world, for Move Corners", {}, {{"Position", 3, nullptr, "v.center"}}, Holds::Nothing, false, true},
            {"normal", "Normal", "Drawn Thing", "Which way a mesh faces, in the world", {}, {{"Normal", 3, "s.normal", "v.normal"}}},
            {"toeye", "To Camera", "Drawn Thing", "The way from here to the camera", {}, {{"Direction", 3, "s.toEye"}}, Holds::Nothing, true, true},
            {"rim", "Rim", "Drawn Thing", "0 where a mesh faces the camera, 1 at its edge", {one({"Power", 1}, 3.0f)}, {{"Value", 1, "pow(saturate(1.0 - dot(s.normal, s.toEye)), $0)"}}, Holds::Nothing, true},
            {"light", "Light", "Drawn Thing", "The 2D light that falls on a sprite", {}, {{"Color", 3, "s.light"}}, Holds::Nothing, true, true},
            {"pixel", "Screen Pixel", "Drawn Thing", "Which pixel of the screen", {}, {{"Pixel", 2, "s.pixel"}}, Holds::Nothing, true, true},
            {"time", "Time", "Drawn Thing", "Seconds, times Speed", {one({"Speed", 1}, 1.0f)}, {{"Seconds", 1, "time() * $0"}}},

            // Fixed values.
            {"value", "Number", "Values", "A number", {}, {{"Value", 1, "$V"}}, Holds::Number, false, true},
            {"fixedcolor", "Color", "Values", "A color", {}, {{"Color", 3, "$V"}}, Holds::Color, false, true},
            {"fixedvector", "Vector", "Values", "Four numbers", {}, {{"Vector", 4, "$V"}}, Holds::Vector, false, true},
            {"split", "Split", "Values", "The numbers of a vector, or of a color", {{"In", 4}}, {{"X", 1, "$0.x"}, {"Y", 1, "$0.y"}, {"Z", 1, "$0.z"}, {"W", 1, "$0.w"}}},
            {"join2", "Join Two", "Values", "Two numbers as one vector", {{"X"}, {"Y"}}, {{"Vector", 2, "float2($0, $1)"}}},
            {"join3", "Join Three", "Values", "Three numbers as a vector or a color", {{"X"}, {"Y"}, {"Z"}}, {{"Vector", 3, "float3($0, $1, $2)"}}},

            // Arithmetic.
            {"add", "Add", "Math", "A + B", {a, b}, {{"Out", 0, "$0 + $1"}}},
            {"subtract", "Subtract", "Math", "A - B", {a, b}, {{"Out", 0, "$0 - $1"}}},
            {"multiply", "Multiply", "Math", "A x B", {one(a, 1.0f), one(b, 1.0f)}, {{"Out", 0, "$0 * $1"}}},
            {"divide", "Divide", "Math", "A / B; 0 where B is", {a, one(b, 1.0f)}, {{"Out", 0, "divided($0, $1)"}}},
            {"power", "Power", "Math", "A to the power of B; less than 0 counts as 0", {a, one(b, 2.0f)}, {{"Out", 0, "pow(max($0, 0.0), $1)"}}},
            {"root", "Square Root", "Math", "", {x}, {{"Out", 0, "sqrt(max($0, 0.0))"}}},
            {"least", "Smaller", "Math", "The smaller of the two", {a, b}, {{"Out", 0, "min($0, $1)"}}},
            {"most", "Larger", "Math", "The larger of the two", {a, b}, {{"Out", 0, "max($0, $1)"}}},
            {"clamp", "Clamp", "Math", "Never under From or over To", {x, {"From", 0}, one({"To", 0}, 1.0f)}, {{"Out", 0, "clamp($0, $1, $2)"}}},
            {"mix", "Mix", "Math", "A where By is 0, B where it's 1", {a, one(b, 1.0f), one({"By", 1}, 0.5f)}, {{"Out", 0, "lerp($0, $1, $2)"}}},
            {"remap", "Change Range", "Math", "What goes from From to To goes from New From to New To", {x, {"From", 1}, one({"To", 1}, 1.0f), {"New From", 1}, one({"New To", 1}, 1.0f)}, {{"Out", 0, "$3 + along($0, $1, $2) * ($4 - $3)"}}},
            {"inverse", "One Minus", "Math", "1 - In", {x}, {{"Out", 0, "1.0 - $0"}}},
            {"negate", "Negate", "Math", "", {x}, {{"Out", 0, "-$0"}}},
            {"absolute", "Without Sign", "Math", "", {x}, {{"Out", 0, "abs($0)"}}},
            {"floor", "Round Down", "Math", "", {x}, {{"Out", 0, "floor($0)"}}},
            {"fraction", "Fraction", "Math", "What's behind the point: it repeats from 0 to 1", {x}, {{"Out", 0, "frac($0)"}}},
            {"sine", "Sine Wave", "Math", "Up and down between -1 and 1", {x}, {{"Out", 0, "sin($0)"}}},
            {"pulse", "Pulse", "Math", "Up and down between 0 and 1, once for each 1 of In", {x}, {{"Out", 0, "0.5 + 0.5 * sin($0 * 6.2831853)"}}},
            {"step", "Step", "Math", "0 under Edge, 1 from there", {x, one({"Edge", 1}, 0.5f)}, {{"Out", 0, "step($1, $0)"}}},
            {"smooth", "Smooth Step", "Math", "0 at From, 1 at To, and smooth between; From can be the larger one", {x, {"From", 1}, one({"To", 1}, 1.0f)}, {{"Out", 0, "smoothstep(0.0, 1.0, along($0, $1, $2))"}}},
            {"choose", "Choose", "Math", "Yes where If is over a half, else No", {{"If", 1}, one({"Yes", 0}, 1.0f), {"No", 0}}, {{"Out", 0, "($0 > 0.5 ? $1 : $2)"}}},
            {"dot", "Dot Product", "Math", "How much two directions agree: 1, 0 or -1", {{"A", 3}, {"B", 3}}, {{"Out", 1, "dot($0, $1)"}}},
            {"length", "Length", "Math", "", {{"In", 3}}, {{"Out", 1, "length($0)"}}},
            {"distance", "Distance", "Math", "Between two places", {{"A", 3}, {"B", 3}}, {{"Out", 1, "distance($0, $1)"}}},
            {"direction", "Normalize", "Math", "The same direction, one long", {{"In", 3, {0, 0, 1, 0}}}, {{"Out", 3, "normalize($0)"}}},
            {"code", "Code", "Math", "A line of Slang of your own, with a, b, c and d", {{"a", 4}, {"b", 4}, {"c", 4}, {"d", 4}}, {{"Out", 4, "$C"}}, Holds::Code, true},

            // Where to read, and shapes.
            {"tile", "Tile and Move", "UV and Shapes", "Repeats and moves the UV", {uv, {"Times", 2, {1, 1, 0, 0}}, {"By", 2}}, {{"UV", 2, "$0 * $1 + $2"}}},
            {"scroll", "Scroll", "UV and Shapes", "Moves the UV as time goes on", {uv, {"Speed", 2, {0.1f, 0, 0, 0}}}, {{"UV", 2, "$0 + $1 * time()"}}},
            {"turn", "Turn", "UV and Shapes", "Turns the UV about a place, in degrees", {uv, {"Degrees", 1}, {"About", 2, {0.5f, 0.5f, 0, 0}}}, {{"UV", 2, "turned($0, $2, $1)"}}},
            {"polar", "Around", "UV and Shapes", "How far from a place, and how far around it (0 to 1)", {uv, {"About", 2, {0.5f, 0.5f, 0, 0}}},
             {{"Far", 1, "length($0 - $1)"}, {"Around", 1, "atan2($0.y - $1.y, $0.x - $1.x) / 6.2831853 + 0.5"}}},
            {"blocks", "Pixelate", "UV and Shapes", "The UV in blocks, so many across and down", {uv, {"Blocks", 2, {16, 16, 0, 0}}}, {{"UV", 2, "(floor($0 * $1) + 0.5) / max($1, 1.0)"}}},
            {"noise", "Noise", "UV and Shapes", "Smooth bumps from 0 to 1", {uv, one({"Scale", 1}, 8.0f)}, {{"Value", 1, "noise($0 * $1)"}}},
            {"clouds", "Clouds", "UV and Shapes", "Noise with finer noise on top", {uv, one({"Scale", 1}, 4.0f)}, {{"Value", 1, "clouds($0 * $1)"}}},
            {"random", "Random", "UV and Shapes", "Another number from 0 to 1 at each place", {uv}, {{"Value", 1, "random($0)"}}},
            {"checker", "Checkers", "UV and Shapes", "0 and 1 in squares", {uv, {"Times", 2, {8, 8, 0, 0}}}, {{"Value", 1, "frac(dot(floor($0 * $1), float2(0.5))) * 2.0"}}},
            {"stripes", "Stripes", "UV and Shapes", "0 and 1 across, Wide from 0 to 1", {uv, one({"Times", 1}, 8.0f), one({"Wide", 1}, 0.5f)}, {{"Value", 1, "step(frac($0.x * $1), $2)"}}},
            {"circle", "Circle", "UV and Shapes", "1 inside it, 0 outside", {uv, {"About", 2, {0.5f, 0.5f, 0, 0}}, one({"Radius", 1}, 0.4f), one({"Soft", 1}, 0.02f)},
             {{"Value", 1, "1.0 - smoothstep($2 - $3, $2 + max($3, 0.0001), length($0 - $1))"}}},
            {"box", "Box", "UV and Shapes", "1 inside it, 0 outside", {uv, {"About", 2, {0.5f, 0.5f, 0, 0}}, {"Size", 2, {0.6f, 0.6f, 0, 0}}, one({"Soft", 1}, 0.02f)},
             {{"Value", 1, "1.0 - smoothstep(-$3, max($3, 0.0001), max(abs($0.x - $1.x) - $2.x * 0.5, abs($0.y - $1.y) - $2.y * 0.5))"}}},

            // Color.
            {"brightness", "Brightness", "Color", "How bright a color looks", {{"Color", 3, {}, nullptr, true}}, {{"Value", 1, "brightness($0)"}}},
            {"saturation", "Saturation", "Color", "0 is gray, 1 as it was, more is stronger", {{"Color", 3, {}, nullptr, true}, one({"By", 1}, 1.0f)}, {{"Color", 3, "lerp(float3(brightness($0)), $0, $1)"}}},
            {"contrast", "Contrast", "Color", "1 is as it was", {{"Color", 3, {}, nullptr, true}, one({"By", 1}, 1.0f)}, {{"Color", 3, "max(($0 - 0.5) * $1 + 0.5, 0.0)"}}},
            {"hue", "Turn Hue", "Color", "Around the color wheel, in degrees", {{"Color", 3, {}, nullptr, true}, {"Degrees", 1}}, {{"Color", 3, "hued($0, $1)"}}},
            {"screen", "Screen", "Color", "Lightens, as two lights on one wall", {{"A", 3, {}, nullptr, true}, {"B", 3, {}, nullptr, true}}, {{"Color", 3, "1.0 - (1.0 - $0) * (1.0 - $1)"}}},
            {"gradient", "Two Colors", "Color", "From one color to another", {{"From", 3, {0, 0, 0, 0}, nullptr, true}, {"To", 3, {1, 1, 1, 0}, nullptr, true}, {"At", 1}}, {{"Color", 3, "lerp($0, $1, saturate($2))"}}},
        };
        return k;
    }();
    return all;
}

// Functions that a node's code uses and custom.slangh doesn't have; written into the shader when they're used.
struct Helper {
    std::string_view name;
    std::string_view code;
};
constexpr std::array<Helper, 4> kHelpers{{
    {"along", "// How far from one number to another: 0 to 1 between them, whichever is larger.\n"
              "vector<float, N> along<let N : int>(vector<float, N> x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }\n"
              "float along(float x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }\n"},
    {"divided", "// 0 where it can't be divided.\n"
                "vector<float, N> divided<let N : int>(vector<float, N> a, vector<float, N> b) { return select(abs(b) < 0.000001, vector<float, N>(0.0), a / b); }\n"
                "float divided(float a, float b) { return abs(b) < 0.000001 ? 0.0 : a / b; }\n"},
    {"turned", "float2 turned(float2 uv, float2 about, float degrees) {\n"
               "    float a = radians(degrees);\n"
               "    float2 d = uv - about;\n"
               "    return about + float2(d.x * cos(a) - d.y * sin(a), d.x * sin(a) + d.y * cos(a));\n}\n"},
    {"hued", "float3 hued(float3 color, float degrees) {\n"
             "    float a = radians(degrees);\n"
             "    float3 gray = float3(0.57735);\n"
             "    return max(color * cos(a) + cross(gray, color) * sin(a) + gray * dot(gray, color) * (1.0 - cos(a)), 0.0);\n}\n"},
}};

std::string literal(float v) {
    if (!std::isfinite(v)) v = 0.0f;
    std::string s = std::format("{}", v);
    if (s.find_first_of(".e") == std::string::npos) s += ".0";
    return s;
}
std::string literal(vec4 v, int width) {
    if (width == 1) return literal(v.x);
    std::string s = std::format("float{}({}, {}", width, literal(v.x), literal(v.y));
    if (width > 2) s += ", " + literal(v.z);
    if (width > 3) s += ", " + literal(v.w);
    return s + ")";
}
float linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
vec4 linear(vec4 c) { return {linear(c.x), linear(c.y), linear(c.z), c.w}; } // as a color setting is, from how it's picked

std::string typeName(int width) { return width == 1 ? "float" : std::format("float{}", width); }

// One width as another: a number for all of them, what's too much left off, what's missing 0 (and 1 for alpha).
std::string as(const std::string& code, int from, int to) {
    if (from == to) return code;
    if (from == 1) return std::format("float{}({})", to, code);
    if (from > to) return code + (to == 1 ? ".x" : to == 2 ? ".xy" : ".xyz");
    std::string out = std::format("float{}({}", to, code);
    for (int i = from; i < to; ++i) out += i == 3 ? ", 1.0" : ", 0.0";
    return out + ")";
}

std::string replaced(std::string s, std::string_view what, std::string_view with) {
    for (usize at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size())) s.replace(at, what.size(), with);
    return s;
}

bool goodName(std::string_view s) {
    // Words the shader has already, or that Slang keeps to itself.
    static const std::set<std::string_view> kTaken{"float", "float2", "float3", "float4", "int", "uint", "bool", "half", "void", "if", "else", "for", "while", "return", "struct", "settings", "time",
                                                   "read", "image", "noise", "clouds", "random", "in", "out", "inout", "texture", "sampler", "true", "false", "static", "const", "let", "var", "func",
                                                   "light", "vertex", "surface", "shell", "brightness", "frame", "custom", "discard", "switch", "case", "do", "break", "continue", "default", "matrix", "vector", "s", "v"};
    return !s.empty() && s.size() <= 40 && !std::isdigit(static_cast<unsigned char>(s.front())) &&
           std::ranges::all_of(s, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }) && !kTaken.contains(s);
}

std::string_view trim(std::string_view s) {
    const usize a = s.find_first_not_of(" \t\r");
    return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}
std::string_view word(std::string_view& s) {
    s = trim(s);
    const usize end = std::min(s.find_first_of(" \t"), s.size());
    const std::string_view w = s.substr(0, end);
    s = trim(s.substr(end));
    return w;
}
bool number(std::string_view& s, float& out) {
    const std::string w(word(s));
    char* end = nullptr;
    const float v = std::strtof(w.c_str(), &end);
    if (w.empty() || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}
bool number(std::string_view& s, int& out) {
    float v = 0.0f;
    if (!number(s, v) || v != std::floor(v) || std::fabs(v) > 1e6f) return false;
    out = static_cast<int>(v);
    return true;
}
std::string oneLine(std::string_view s) {
    std::string out(trim(s));
    std::ranges::replace_if(out, [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return out;
}

u64 hashOf(std::string_view s) { // the same for either kind of line end
    u64 h = 1469598103934665603ull;
    for (const char c : s)
        if (c != '\r') h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

usize graphStart(std::string_view text) {
    constexpr std::string_view kStart = "//# graph ";
    for (usize at = text.find(kStart); at != std::string_view::npos; at = text.find(kStart, at + 1))
        if (at == 0 || text[at - 1] == '\n') return at;
    return std::string_view::npos;
}

// Writes the statements of one stage.
class Writer {
public:
    Writer(const ShaderGraph& graph, bool corners, std::vector<ShaderGraphProblem>& problems) : m_graph(graph), m_corners(corners), m_problems(problems) {}

    std::string body;
    std::set<std::string_view> helpers;

    // What's connected to an input, as code `width` wide.
    std::string input(const Node& node, int index, int width) {
        const Kind* kind = findShaderNodeKind(node.kind);
        const Kind::Input& in = kind->inputs[static_cast<usize>(index)];
        if (const Link* link = m_graph.into(node.id, index)) {
            const Node* from = m_graph.find(link->from);
            return as(output(*from, link->output), m_graph.widthOf(from->id, link->output), width);
        }
        if (in.own) return m_corners ? "v.uv" : "s.uv";
        const vec4 v = static_cast<usize>(index) < node.inputs.size() ? node.inputs[static_cast<usize>(index)] : in.value;
        if (in.width == 0) return as(literal(v.x), 1, width);
        return literal(in.color ? linear(v) : v, width);
    }

private:
    std::string output(const Node& node, int index) {
        const auto key = std::pair(node.id, index);
        if (const auto it = m_made.find(key); it != m_made.end()) return it->second;
        const Kind* kind = findShaderNodeKind(node.kind);
        const Kind::Output& out = kind->outputs[static_cast<usize>(index)];
        const int width = m_graph.widthOf(node.id, index);
        const char* code = m_corners && out.corner ? out.corner : out.code;
        if ((m_corners && kind->pixelOnly) || !code) {
            m_problems.push_back({node.id, m_corners ? std::format("{} can't move corners: it's known for each pixel only", kind->title) : std::format("{} is for Move Corners only", kind->title)});
            return m_made[key] = literal(vec4{}, width);
        }
        std::string text = code;
        const int widest = widestOf(node, *kind);
        for (usize i = 0; i < kind->inputs.size(); ++i) {
            const std::string mark = std::format("${}", i);
            if (text.find(mark) == std::string::npos && kind->holds != Holds::Code) continue;
            const Kind::Input& in = kind->inputs[i];
            const std::string value = input(node, static_cast<int>(i), in.width == 0 ? widest : in.width);
            if (kind->holds == Holds::Code) m_arguments[i] = value;
            else text = replaced(std::move(text), mark, atom(value));
        }
        if (kind->isSetting()) text = replaced(std::move(text), "$S", kind->holds == Holds::Texture ? node.name : "settings." + node.name);
        if (text == "$V") text = literal(kind->holds == Holds::Color ? linear(node.value) : node.value, width);
        for (const Helper& h : kHelpers)
            if (text.find(std::string(h.name) + "(") != std::string::npos) helpers.insert(h.name);
        if (kind->inlined) return m_made[key] = text;
        const std::string name = kind->outputs.size() > 1 ? std::format("{}{}{}", node.kind, node.id, out.name) : std::format("{}{}", node.kind, node.id);
        if (kind->holds == Holds::Code) {
            const std::string own = oneLine(node.code);
            if (own.empty()) {
                m_problems.push_back({node.id, "Code has no line of its own yet"});
                return m_made[key] = literal(vec4{}, width);
            }
            body += std::format("    float4 {};\n    {{\n        float4 a = {}, b = {}, c = {}, d = {};\n        {} = float4({});\n    }}\n", name, m_arguments[0], m_arguments[1], m_arguments[2], m_arguments[3], name, own);
        } else {
            body += std::format("    {} {} = {};\n", typeName(width), name, text);
        }
        return m_made[key] = name;
    }

    // Code that can stand beside an operator, or before a dot.
    static std::string atom(const std::string& s) { return s.starts_with('-') ? "(" + s + ")" : s; }

    int widestOf(const Node& node, const Kind& kind) const {
        int widest = 1;
        for (usize i = 0; i < kind.inputs.size(); ++i)
            if (kind.inputs[i].width == 0)
                if (const Link* l = m_graph.into(node.id, static_cast<int>(i))) widest = std::max(widest, m_graph.widthOf(l->from, l->output));
        return widest;
    }

    const ShaderGraph& m_graph;
    bool m_corners;
    std::vector<ShaderGraphProblem>& m_problems;
    std::map<std::pair<int, int>, std::string> m_made;
    std::array<std::string, 4> m_arguments;
};

} // namespace

std::span<const ShaderNodeKind> shaderNodeKinds() { return kinds(); }

const ShaderNodeKind* findShaderNodeKind(std::string_view id) {
    const auto it = std::ranges::find_if(kinds(), [&](const Kind& k) { return id == k.id; });
    return it == kinds().end() ? nullptr : &*it;
}

ShaderGraph ShaderGraph::fresh() {
    ShaderGraph g;
    const int surface = g.add(kSurface, {800, 40}), own = g.add("own", {540, -60}), color = g.add("color", {60, 120}), amount = g.add("number", {60, 260});
    const int noise = g.add("clouds", {60, 380}), scroll = g.add("scroll", {-180, 380}), tinted = g.add("multiply", {300, 150}), glow = g.add("multiply", {540, 190});
    Node* c = g.find(color);
    c->name = "tint";
    c->hint = "What color the glow has";
    c->value = {1.0f, 0.8f, 0.4f, 0.0f};
    Node* a = g.find(amount);
    a->name = "amount";
    a->hint = "How strong it is";
    a->value.x = 0.5f;
    a->max = 2.0f;
    g.connect({scroll, 0, noise, 0});
    g.connect({color, 0, tinted, 0});
    g.connect({noise, 0, tinted, 1});
    g.connect({tinted, 0, glow, 0});
    g.connect({amount, 0, glow, 1});
    g.connect({own, 0, surface, 0});
    g.connect({glow, 0, surface, 2});
    return g;
}

ShaderGraph::Node* ShaderGraph::find(int id) {
    const auto it = std::ranges::find(nodes, id, &Node::id);
    return it == nodes.end() ? nullptr : &*it;
}
const ShaderGraph::Node* ShaderGraph::find(int id) const { return const_cast<ShaderGraph*>(this)->find(id); }

int ShaderGraph::add(std::string_view kind, math::vec2 at) {
    const Kind* k = findShaderNodeKind(kind);
    if (!k || (kind == kSurface || kind == kCorners ? std::ranges::find(nodes, kind, &Node::kind) != nodes.end() : false)) return 0;
    Node n;
    for (const Node& other : nodes) n.id = std::max(n.id, other.id);
    ++n.id;
    n.kind = kind;
    n.at = at;
    for (const Kind::Input& in : k->inputs) n.inputs.push_back(in.value);
    if (k->isSetting()) n.name = freeName(k->holds == Holds::NumberSetting ? "amount" : k->holds == Holds::ColorSetting ? "tint" : k->holds == Holds::Toggle ? "on" : k->holds == Holds::Texture ? "pattern" : "offset");
    if (k->holds == Holds::Color || k->holds == Holds::ColorSetting) n.value = {1, 1, 1, 0};
    if (k->holds == Holds::NumberSetting) {
        n.value.x = 1.0f;
        n.max = 1.0f;
    }
    if (k->holds == Holds::Code) n.code = "a * b";
    nodes.push_back(std::move(n));
    return nodes.back().id;
}

void ShaderGraph::remove(int id) {
    const Node* n = find(id);
    if (!n || n->kind == kSurface) return;
    std::erase_if(links, [&](const Link& l) { return l.from == id || l.to == id; });
    std::erase_if(nodes, [&](const Node& other) { return other.id == id; });
}

const ShaderGraph::Link* ShaderGraph::into(int node, int input) const {
    const auto it = std::ranges::find_if(links, [&](const Link& l) { return l.to == node && l.input == input; });
    return it == links.end() ? nullptr : &*it;
}

bool ShaderGraph::leadsTo(int from, int to) const {
    if (from == to) return true;
    std::set<int> seen{from};
    std::vector<int> next{from};
    while (!next.empty()) {
        const int at = next.back();
        next.pop_back();
        for (const Link& l : links)
            if (l.from == at && seen.insert(l.to).second) {
                if (l.to == to) return true;
                next.push_back(l.to);
            }
    }
    return false;
}

bool ShaderGraph::connect(Link link) {
    const Node *from = find(link.from), *to = find(link.to);
    const Kind *a = from ? findShaderNodeKind(from->kind) : nullptr, *b = to ? findShaderNodeKind(to->kind) : nullptr;
    if (!a || !b || link.output < 0 || link.input < 0 || static_cast<usize>(link.output) >= a->outputs.size() || static_cast<usize>(link.input) >= b->inputs.size()) return false;
    if (leadsTo(link.to, link.from)) return false;
    disconnect(link.to, link.input);
    links.push_back(link);
    return true;
}

void ShaderGraph::disconnect(int node, int input) {
    std::erase_if(links, [&](const Link& l) { return l.to == node && l.input == input; });
}

std::string ShaderGraph::freeName(std::string_view wanted, int except) const {
    std::string base;
    for (const char c : wanted)
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') base += c;
        else if (c == ' ' || c == '-') base += '_';
    if (base.empty() || std::isdigit(static_cast<unsigned char>(base.front()))) base = "setting" + base;
    if (base.size() > 32) base.resize(32);
    std::string name = base;
    for (int n = 2; !goodName(name) || std::ranges::any_of(nodes, [&](const Node& o) { return o.id != except && o.name == name; }); ++n) name = std::format("{}{}", base, n);
    return name;
}

int ShaderGraph::widthOf(int node, int output) const {
    const Node* n = find(node);
    const Kind* k = n ? findShaderNodeKind(n->kind) : nullptr;
    if (!k || output < 0 || static_cast<usize>(output) >= k->outputs.size()) return 1;
    if (const int w = k->outputs[static_cast<usize>(output)].width; w > 0) return w;
    int widest = 1;
    for (usize i = 0; i < k->inputs.size(); ++i)
        if (k->inputs[i].width == 0)
            if (const Link* l = into(node, static_cast<int>(i))) widest = std::max(widest, widthOf(l->from, l->output));
    return widest;
}

std::string shaderGraphCode(const ShaderGraph& graph, std::vector<ShaderGraphProblem>& problems) {
    std::string head = "// Written by the graph under it: change that, in the Material Graph panel.\n";
    if (!graph.sprite && !graph.mesh) problems.push_back({0, "it's for neither sprites nor meshes"});
    head += graph.sprite && graph.mesh ? "//@ sprite, mesh\n" : graph.mesh ? "//@ mesh\n" : "//@ sprite\n";
    if (graph.cutout) head += "//@ cutout\n";
    if (graph.margin > 0.0f) head += std::format("//@ margin {}\n", std::clamp(graph.margin, 0.0f, 256.0f));

    // The settings, each once, in the order they're down the page.
    std::vector<const Node*> settings;
    for (const Node& n : graph.nodes)
        if (const Kind* k = findShaderNodeKind(n.kind); k && k->isSetting()) settings.push_back(&n);
    std::ranges::stable_sort(settings, {}, [](const Node* n) { return n->at.y; });
    usize values = 0, textures = 0;
    for (const Node* n : settings) {
        const Holds holds = findShaderNodeKind(n->kind)->holds;
        if (!goodName(n->name)) problems.push_back({n->id, std::format("'{}' can't be a setting's name: letters, digits and _, and not a word of the shader's own", n->name)});
        else if (std::ranges::any_of(settings, [&](const Node* o) { return o != n && o->name == n->name && o->id < n->id; })) problems.push_back({n->id, std::format("there's a setting {} already", n->name)});
        if (++(holds == Holds::Texture ? textures : values) == (holds == Holds::Texture ? 5u : 16u)) problems.push_back({n->id, holds == Holds::Texture ? "a shader has at most 4 textures" : "a shader has at most 15 settings besides textures"});
        const std::string hint = n->hint.empty() ? std::string() : "  " + oneLine(n->hint);
        switch (holds) {
        case Holds::NumberSetting: {
            head += std::format("//@ float {} = {}", n->name, n->value.x);
            if (n->max > n->min) head += std::format(" {} {}", n->min, n->max);
            break;
        }
        case Holds::ColorSetting: head += std::format("//@ color {} = {} {} {}", n->name, n->value.x, n->value.y, n->value.z); break;
        case Holds::VectorSetting: head += std::format("//@ vector {} = {} {} {} {}", n->name, n->value.x, n->value.y, n->value.z, n->value.w); break;
        case Holds::Toggle: head += std::format("//@ toggle {} = {}", n->name, n->value.x > 0.5f ? "on" : "off"); break;
        default: head += std::format("//@ texture {}{}", n->name, n->raw ? " raw" : ""); break;
        }
        head += hint + "\n";
    }

    std::set<std::string_view> helpers;
    std::string functions;
    if (const auto node = std::ranges::find(graph.nodes, std::string_view(ShaderGraph::kCorners), &Node::kind); node != graph.nodes.end() && graph.into(node->id, 0)) {
        Writer w(graph, true, problems);
        const std::string by = w.input(*node, 0, 3);
        functions += std::format("\nvoid vertex(inout Vertex v) {{\n{}    v.position += {};\n}}\n", w.body, by);
        helpers.merge(w.helpers);
    }
    const auto surface = std::ranges::find(graph.nodes, std::string_view(ShaderGraph::kSurface), &Node::kind);
    std::string body, ends;
    if (surface == graph.nodes.end()) problems.push_back({0, "it has no Surface"});
    else {
        static constexpr std::array<std::pair<const char*, int>, 7> kFields{{{"color", 3}, {"alpha", 1}, {"emissive", 3}, {"metallic", 1}, {"roughness", 1}, {"occlusion", 1}, {"normal", 3}}};
        Writer w(graph, false, problems);
        std::vector<std::pair<usize, std::string>> to;
        for (usize i = 0; i < kFields.size(); ++i)
            if (graph.into(surface->id, static_cast<int>(i))) to.emplace_back(i, w.input(*surface, static_cast<int>(i), kFields[i].second));
        for (const auto& [i, code] : to) ends += std::format("    s.{} = {};\n", kFields[i].first, code);
        body = std::move(w.body);
        helpers.merge(w.helpers);
    }
    functions += std::format("\nvoid surface(inout Surface s) {{\n{}{}}}\n", body, ends);
    for (const Helper& h : kHelpers)
        if (helpers.contains(h.name)) head += "\n" + std::string(h.code);
    return head + functions;
}

std::string writeShaderGraph(const ShaderGraph& graph, std::vector<ShaderGraphProblem>& problems) {
    std::string out = shaderGraphCode(graph, problems) + "\n";
    std::string g = std::format("{} graph 1 {:016x}\n", kMark, hashOf(out));
    g += std::format("{} draws {}{}{}\n", kMark, graph.sprite && graph.mesh ? "both" : graph.mesh ? "mesh" : graph.sprite ? "sprite" : "nothing", graph.cutout ? " cutout" : "",
                     graph.margin > 0.0f ? std::format(" margin {}", graph.margin) : "");
    for (const Node& n : graph.nodes) {
        const Kind* k = findShaderNodeKind(n.kind);
        if (!k) continue;
        g += std::format("{} node {} {} {} {}\n", kMark, n.id, n.kind, std::round(n.at.x), std::round(n.at.y));
        for (usize i = 0; i < k->inputs.size() && i < n.inputs.size(); ++i)
            if (const vec4 v = n.inputs[i]; !(v == k->inputs[i].value)) g += std::format("{}   in {} {} {} {} {}\n", kMark, i, v.x, v.y, v.z, v.w);
        if (k->holds == Holds::Nothing) continue;
        if (!n.name.empty()) g += std::format("{}   name {}\n", kMark, oneLine(n.name));
        if (!n.hint.empty()) g += std::format("{}   hint {}\n", kMark, oneLine(n.hint));
        if (!n.code.empty()) g += std::format("{}   code {}\n", kMark, oneLine(n.code));
        if (!(n.value == vec4{})) g += std::format("{}   value {} {} {} {}\n", kMark, n.value.x, n.value.y, n.value.z, n.value.w);
        if (n.min != 0.0f || n.max != 0.0f) g += std::format("{}   limits {} {}\n", kMark, n.min, n.max);
        if (n.raw) g += std::format("{}   raw\n", kMark);
    }
    for (const Link& l : graph.links) g += std::format("{} link {} {} {} {}\n", kMark, l.from, l.output, l.to, l.input);
    return out + g;
}

std::optional<ShaderGraphFile> readShaderGraph(std::string_view text) {
    const usize at = graphStart(text);
    if (at == std::string_view::npos) return std::nullopt;
    ShaderGraphFile file;
    ShaderGraph& g = file.graph;
    std::vector<Link> links;
    Node* node = nullptr;
    int line = static_cast<int>(std::ranges::count(text.substr(0, at), '\n'));
    for (std::string_view rest = text.substr(at); !rest.empty();) {
        const usize end = std::min(rest.find('\n'), rest.size());
        std::string_view s = trim(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        ++line;
        if (s.empty()) continue;
        const auto wrong = [&](std::string_view why) { file.errors.push_back(std::format("line {}: {}", line, why)); };
        if (!s.starts_with(kMark)) {
            wrong("code under the graph");
            continue;
        }
        s.remove_prefix(kMark.size());
        const std::string_view what = word(s);
        if (what == "graph") {
            int version = 0;
            if (!number(s, version) || version != 1) wrong("this graph is from a newer Ayana");
            file.edited = trim(s) != std::format("{:016x}", hashOf(text.substr(0, at)));
        } else if (what == "draws") {
            const std::string_view on = word(s);
            g.sprite = on == "both" || on == "sprite";
            g.mesh = on == "both" || on == "mesh";
            while (!s.empty()) {
                const std::string_view w = word(s);
                if (w == "cutout") g.cutout = true;
                else if (w != "margin" || !number(s, g.margin)) {
                    wrong(std::format("'{}' isn't known", w));
                    break;
                }
            }
        } else if (what == "node") {
            Node n;
            const bool numbered = number(s, n.id);
            n.kind = word(s);
            const Kind* k = findShaderNodeKind(n.kind);
            node = nullptr;
            if (!numbered || n.id <= 0 || g.find(n.id) || !number(s, n.at.x) || !number(s, n.at.y)) wrong("a node is a number, a kind and a place");
            else if (!k) wrong(std::format("there's no node called '{}'", n.kind));
            else {
                for (const Kind::Input& in : k->inputs) n.inputs.push_back(in.value);
                g.nodes.push_back(std::move(n));
                node = &g.nodes.back();
            }
        } else if (what == "link") {
            Link l;
            if (number(s, l.from) && number(s, l.output) && number(s, l.to) && number(s, l.input)) links.push_back(l);
            else wrong("a link is four numbers");
        } else if (!node) {
            wrong(std::format("'{}' belongs to a node", what));
        } else if (what == "in") {
            int i = 0;
            vec4 v;
            if (number(s, i) && i >= 0 && static_cast<usize>(i) < node->inputs.size() && number(s, v.x) && number(s, v.y) && number(s, v.z) && number(s, v.w)) node->inputs[static_cast<usize>(i)] = v;
            else wrong("an input is its number and four more");
        } else if (what == "name") node->name = s;
        else if (what == "hint") node->hint = s;
        else if (what == "code") node->code = s;
        else if (what == "raw") node->raw = true;
        else if (what == "value") {
            if (!number(s, node->value.x) || !number(s, node->value.y) || !number(s, node->value.z) || !number(s, node->value.w)) wrong("a value is four numbers");
        } else if (what == "limits") {
            if (!number(s, node->min) || !number(s, node->max)) wrong("limits are two numbers");
        } else wrong(std::format("'{}' isn't known", what));
    }
    for (const Link& l : links)
        if (g.into(l.to, l.input) || !g.connect(l)) file.errors.push_back(std::format("the link from {} to {} leads nowhere, or in a circle", l.from, l.to));
    if (std::ranges::find(g.nodes, std::string_view(ShaderGraph::kSurface), &Node::kind) == g.nodes.end()) file.errors.push_back("there's no Surface");
    return file;
}

std::string withoutShaderGraph(std::string_view text) {
    std::string out(text.substr(0, std::min(graphStart(text), text.size())));
    const std::string_view written = "// Written by the graph under it: change that, in the Material Graph panel.\n";
    if (out.starts_with(written)) out.erase(0, written.size());
    while (out.ends_with("\n\n")) out.pop_back();
    return out;
}

} // namespace ayana::editor
