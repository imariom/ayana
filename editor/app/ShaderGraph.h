#pragma once

#include <ayana/core/Types.h>
#include <ayana/math/Math.h>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Material graphs (D-374): boxes and wires that write a project's shader (D-354). The graph is in the .shader file itself, as comments under
// the code it wrote, so whatever reads such a file goes on working, and the code is there to read. The graph is the editor's only.
namespace ayana::editor {

// What a node can be. `width`: how many numbers a value has, 1 to 4; 0: as many as the widest thing connected to such an input.
struct ShaderNodeKind {
    struct Input {
        const char* name;
        int width = 1;
        math::vec4 value{};         // when nothing is connected
        const char* own = nullptr;  // or this code instead: "uv", the place in the picture
        bool color = false;         // the value is picked as one
        bool needed = false;        // does nothing unless it's connected (the Surface's)
    };
    struct Output {
        const char* name;
        int width = 1;
        // Slang. $0 to $3: the inputs; $T: the type of the widest; $S: the setting; $V: the node's value; $C: its own code.
        const char* code;
        const char* corner = nullptr; // the same for the corners' stage, where it isn't the same
    };
    enum class Holds : u8 { Nothing, Number, Vector, Color, Toggle, Texture, NumberSetting, VectorSetting, ColorSetting, Code };
    const char* id;
    const char* title;
    const char* group;
    const char* hint;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    Holds holds = Holds::Nothing;
    bool pixelOnly = false; // it can't move corners
    bool inlined = false;   // short enough to stand where it's used
    bool isSetting() const { return holds == Holds::NumberSetting || holds == Holds::VectorSetting || holds == Holds::ColorSetting || holds == Holds::Toggle || holds == Holds::Texture; }
};
std::span<const ShaderNodeKind> shaderNodeKinds();
const ShaderNodeKind* findShaderNodeKind(std::string_view id);

struct ShaderGraph {
    static constexpr const char* kSurface = "surface"; // the node each graph has one of
    static constexpr const char* kCorners = "corners"; // moves the corners

    struct Node {
        int id = 0;
        std::string kind;
        math::vec2 at{};
        std::vector<math::vec4> inputs; // their values, for those with nothing connected
        std::string name, hint, code;   // a setting's; the Code node's
        math::vec4 value{};
        float min = 0.0f, max = 0.0f;
        bool raw = false;               // a texture with data, not colors
        bool operator==(const Node&) const = default;
    };
    struct Link {
        int from = 0, output = 0, to = 0, input = 0;
        bool operator==(const Link&) const = default;
    };
    std::vector<Node> nodes;
    std::vector<Link> links;
    bool sprite = true, mesh = true, cutout = false;
    float margin = 0.0f;
    bool operator==(const ShaderGraph&) const = default;

    static ShaderGraph fresh(); // what New Material Graph makes: a shimmer to start from
    Node* find(int id);
    const Node* find(int id) const;
    int add(std::string_view kind, math::vec2 at);
    void remove(int id); // with its wires; the Surface stays
    const Link* into(int node, int input) const;
    // In place of what was connected there. False when it would go round in a circle, or there's no such thing.
    bool connect(Link link);
    void disconnect(int node, int input);
    bool leadsTo(int from, int to) const;
    std::string freeName(std::string_view wanted, int except = 0) const; // for a setting
    int widthOf(int node, int output) const;                              // of what comes out
};

struct ShaderGraphProblem {
    int node = 0; // 0: the graph's
    std::string text;
};
// The shader it writes, without the graph. With problems, it's still whole, but for what they're about.
std::string shaderGraphCode(const ShaderGraph& graph, std::vector<ShaderGraphProblem>& problems);

// The file: the code, and the graph under it.
std::string writeShaderGraph(const ShaderGraph& graph, std::vector<ShaderGraphProblem>& problems);
struct ShaderGraphFile {
    ShaderGraph graph;
    bool edited = false;             // the code isn't what the graph wrote: someone changed it
    std::vector<std::string> errors; // lines that can't be read. Writing it again would lose them.
};
std::optional<ShaderGraphFile> readShaderGraph(std::string_view text); // null: this shader has no graph
std::string withoutShaderGraph(std::string_view text);                 // the code alone, as a shader written by hand

} // namespace ayana::editor
