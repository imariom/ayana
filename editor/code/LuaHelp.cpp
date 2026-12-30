// Lua's help (TODO 8.2, D-420): Luau's own analysis, with what the engine declares in ayana.d.luau (D-054).
//
// Ayana's scripts seldom say what a parameter is, but the engine does: `self` is the object, `dt` a number. So, before a script is
// analysed, those of its functions get their types written behind them; every place is then counted back to the script's own.

#include "CodeHelp.h"

#include <Luau/Ast.h>
#include <Luau/AstQuery.h>
#include <Luau/Autocomplete.h>
#include <Luau/BuiltinDefinitions.h>
#include <Luau/Config.h>
#include <Luau/ConfigResolver.h>
#include <Luau/FileResolver.h>
#include <Luau/Frontend.h>
#include <Luau/Parser.h>
#include <Luau/ToString.h>
#include <Luau/Type.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <ranges>
#include <set>
#include <sstream>
#include <unordered_map>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

const std::string kScript = "script";

// What a package's Editor scripts have besides (docs/EXTENSIONS.md, D-410): they're drawn by the editor, in editor/app/Extensions.cpp.
constexpr const char* kEditorDefinitions = R"(
declare extern type EditorUi with
    --- Writes a line.
    text: (s: any) -> ()
    --- Writes a line in a quieter color.
    note: (s: any) -> ()
    --- A heading.
    heading: (s: any) -> ()
    --- Some room.
    space: () -> ()
    --- A line across.
    separator: () -> ()
    --- A button: true when it's pressed.
    button: (label: string, options: { icon: string?, tip: string?, disabled: boolean? }?) -> boolean
    --- The next `n` buttons share a line.
    row: (n: number) -> ()
    --- On or off. Returns the value, and whether it has just been changed.
    toggle: (label: string, value: boolean, options: { tip: string? }?) -> (boolean, boolean)
    --- A number: a slider when its range is small enough for one. Returns the value, and whether it has just been changed.
    number: (label: string, value: number, options: { min: number?, max: number?, step: number?, tip: string? }?) -> (number, boolean)
    --- A text. Changed when it's left or Return is pressed.
    field: (label: string, text: string, options: { tip: string? }?) -> (string, boolean)
    --- One of a few. Returns the value, and whether it has just been changed.
    choice: (label: string, value: any, choices: { any }) -> (any, boolean)
    --- Three numbers. Returns the value, and whether it has just been changed.
    vector: (label: string, value: vector) -> (vector, boolean)
    --- A color. Returns the value, and whether it has just been changed.
    color: (label: string, value: any) -> (any, boolean)
    --- An asset of a kind, by its path. Returns the path, and whether it has just been changed.
    asset: (label: string, path: string, kind: string?) -> (string, boolean)
    --- Rows to pick one from. Returns which, and whether it has just been changed.
    list: (items: { any }, index: number?) -> (number, boolean)
    --- How much is done, from 0 to 1.
    progress: (label: string, part: number) -> ()
end
declare extern type EditorView with
    --- Draws a line in the Scene view. The color: "accent", "good", "warning", "error" or "text".
    line: (from: vector, to: vector, color: string?) -> ()
    --- Draws a circle on the ground.
    circle: (center: vector, radius: number, color: string?) -> ()
    --- Writes at a place in the world.
    text: (at: vector, text: string, color: string?) -> ()
end
declare extern type EditorHit with
    --- Where the mouse meets something.
    read point: vector
    --- The way that surface faces.
    read normal: vector
    --- The object under the mouse, or nil.
    read object: Entity?
    --- Whether Alt is held.
    read alt: boolean
    --- Whether Shift is held.
    read shift: boolean
end
declare editor: {
    --- Adds a panel. `draw` is called for every frame that shows it.
    panel: (what: { title: string, icon: string?, draw: (ui: EditorUi) -> () }) -> (),
    --- Adds a menu item: path = "Tools/Fence/Close", keys = "Mod+Alt+F".
    menu: (what: { path: string, keys: string?, run: () -> (), enabled: (() -> boolean)? }) -> (),
    --- Adds a part to the Inspector, for the objects with a component or a script.
    inspector: (what: { title: string, icon: string?, component: string?, script: string?, draw: (ui: EditorUi, object: Entity) -> () }) -> (),
    --- Reads files of a kind that Ayana doesn't know. `run` returns a table: file names and what's in them.
    importer: (what: { files: { string }, run: (file: { name: string, stem: string, text: string }) -> any }) -> (),
    --- Adds a tool to the Scene view.
    tool: (what: { name: string, help: string?, icon: string?, press: ((hit: EditorHit?) -> ())?, drag: ((hit: EditorHit?) -> ())?, release: ((hit: EditorHit?) -> ())?, draw: ((view: EditorView, hit: EditorHit?) -> ())? }) -> (),
    --- The selected objects, the main one last.
    selection: () -> { Entity },
    --- Selects an object, a list of them, or nothing.
    select: (object: any) -> (),
    --- Makes an object: a kind such as "Cube", or a prefab, model, picture or sound by its path.
    create: (what: string, at: vector?) -> Entity,
    --- Everything in the function is one undo step.
    step: (name: string, run: () -> ()) -> (),
    --- A script's property; its default when it isn't set.
    property: (object: Entity, script: string, name: string) -> any,
    --- Sets a script's property.
    set_property: (object: Entity, script: string, name: string, value: any) -> (),
    --- The paths of the project's assets: all, or those of a kind such as "Texture".
    assets: (kind: string?) -> { string },
    --- Writes a file in Assets.
    write: (path: string, text: string) -> (),
    --- Whether the game runs.
    playing: () -> boolean,
}
)";

struct Added { // written into a line before the analysis
    int column = 0, length = 0;
    int extra = 0; // of what was added before it on the line
};

struct Files final : Luau::FileResolver {
    std::string text;
    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName&) override { return Luau::SourceCode{text, Luau::SourceCode::Script}; }
};
struct Configs final : Luau::ConfigResolver {
    Luau::Config config;
    const Luau::Config& getConfig(const Luau::ModuleName&, const Luau::TypeCheckLimits&) const override { return config; }
};

// What the engine gives a function that it calls.
const char* givenType(std::string_view function, std::string_view parameter) {
    if (parameter == "self") return "Entity";
    if (!function.starts_with("on_")) return nullptr;
    if (parameter == "other" && (function.find("trigger") != std::string_view::npos || function.find("collision") != std::string_view::npos)) return "Entity";
    if ((parameter == "dt" || parameter == "step") && function.ends_with("update")) return "number";
    if (parameter == "path" && function == "on_scene_loaded") return "string";
    if (parameter == "name" && function == "on_animation_event") return "string";
    return nullptr;
}

struct Untyped final : Luau::AstVisitor {
    std::vector<std::pair<Luau::Position, std::string>> types;
    std::map<std::string, std::string> properties; // properties = { speed = 5 }: each name and what it is

    std::set<std::string> assigned; // globals that the script makes

    void look(std::string_view name, const Luau::AstExprFunction* f) {
        for (const Luau::AstLocal* a : f->args)
            if (!a->annotation)
                if (const char* type = givenType(name, a->name.value)) types.emplace_back(a->location.end, std::string(": ") + type);
    }
    bool visit(Luau::AstStatFunction* s) override {
        if (const auto* g = s->name->as<Luau::AstExprGlobal>()) {
            look(g->name.value, s->func);
            assigned.insert(g->name.value);
        }
        return true;
    }
    bool visit(Luau::AstStatLocalFunction* s) override {
        look(s->name->name.value, s->func);
        return true;
    }
    bool visit(Luau::AstStatAssign* s) override {
        for (const Luau::AstExpr* v : s->vars)
            if (const auto* g = v->as<Luau::AstExprGlobal>()) assigned.insert(g->name.value);
        for (usize i = 0; i < std::min(s->vars.size, s->values.size); ++i) {
            const auto* g = s->vars.data[i]->as<Luau::AstExprGlobal>();
            const auto* t = s->values.data[i]->as<Luau::AstExprTable>();
            if (!g || !t || std::string_view(g->name.value) != "properties") continue;
            for (const Luau::AstExprTable::Item& item : t->items) {
                const auto* key = item.key ? item.key->as<Luau::AstExprConstantString>() : nullptr;
                if (!key) continue;
                const Luau::AstExpr* v = item.value;
                const auto* call = v->as<Luau::AstExprCall>();
                const auto* called = call ? call->func->as<Luau::AstExprGlobal>() : nullptr;
                const bool range = called && std::string_view(called->name.value) == "range", vec = called && std::string_view(called->name.value) == "vec";
                properties[std::string(key->value.data, key->value.size)] = v->is<Luau::AstExprConstantBool>() ? "boolean" : v->is<Luau::AstExprConstantString>() ? "string" : vec ? "vector" : v->is<Luau::AstExprConstantNumber>() || v->is<Luau::AstExprUnary>() || range ? "number" : "";
            }
        }
        return true;
    }
};

// "---" comments in the definitions, under the names Luau gives what they're about: "@ayana/global/scene.find", "@ayana/globaltype/Entity.tag".
std::unordered_map<std::string, std::string> docsOf(const std::string& definitions) {
    std::unordered_map<std::string, std::string> docs;
    std::istringstream in(definitions);
    std::string line, doc, inside;
    const auto word = [](std::string_view s) {
        usize n = 0;
        while (n < s.size() && isWordByte(s[n])) ++n;
        return std::string(s.substr(0, n));
    };
    while (std::getline(in, line)) {
        if (line.ends_with('\r')) line.pop_back();
        const usize first = line.find_first_not_of(' ');
        if (first == std::string::npos) {
            doc.clear();
            continue;
        }
        std::string_view s = std::string_view(line).substr(first);
        if (s.starts_with("---")) {
            s.remove_prefix(3);
            if (s.starts_with(' ')) s.remove_prefix(1);
            if (!doc.empty()) doc += ' ';
            doc += s;
            continue;
        }
        const auto starts = [&](std::string_view with) {
            if (!s.starts_with(with)) return false;
            s.remove_prefix(with.size());
            return true;
        };
        if (first == 0) {
            inside.clear();
            if (starts("declare extern type ")) {
                inside = "@ayana/globaltype/" + word(s);
                if (!doc.empty()) docs[inside] = doc;
            } else if (starts("declare function ")) {
                if (!doc.empty()) docs["@ayana/global/" + word(s)] = doc;
            } else if (starts("declare ")) {
                const std::string name = "@ayana/global/" + word(s);
                if (!doc.empty()) docs[name] = doc;
                if (s.ends_with("{")) inside = name;
            } else if (starts("export type ") || starts("type ")) {
                if (!doc.empty()) docs["@ayana/globaltype/" + word(s)] = doc;
            }
        } else if (!inside.empty() && !doc.empty()) {
            if (!starts("read ")) starts("function ");
            if (const std::string name = word(s); !name.empty()) docs[inside + "." + name] = doc;
        }
        doc.clear();
    }
    return docs;
}

// The functions that the engine calls (docs/SCRIPTING.md), whole.
struct Called {
    const char *name, *takes, *doc;
};
constexpr Called kCalled[] = {
    {"on_enable", "self", "Each time it turns on: enabled, on an active object."},
    {"on_start", "self", "Once, the first time it's on, before its first update."},
    {"on_update", "self, dt", "Every frame, before physics; dt in seconds."},
    {"on_fixed_update", "self, step", "Before each physics step; step is always 1/60 s."},
    {"on_late_update", "self, dt", "Every frame, after physics and every on_update: cameras, followers."},
    {"on_disable", "self", "Each time it turns off, including just before it's destroyed."},
    {"on_destroy", "self", "Removed, or its object destroyed, if it was ever on."},
    {"on_trigger_enter", "self, other", "A trigger collider started overlapping."},
    {"on_trigger_exit", "self, other", "A trigger collider stopped overlapping."},
    {"on_collision_enter", "self, other", "Two solid colliders started touching."},
    {"on_collision_exit", "self, other", "Two solid colliders stopped touching."},
    {"on_scene_loaded", "self, path", "After scene.load or scene.load_additive, once the new scene's scripts have started."},
    {"on_animation_event", "self, name", "An event of a clip, set in the Animator panel."},
};

class LuaScripts {
public:
    LuaScripts(const CodeHelpSetup& setup, bool ofEditor) : m_frontend(Luau::SolverMode::New, &m_files, &m_configs, options()), m_ofEditor(ofEditor) {
        m_configs.config.mode = Luau::Mode::Strict;
        Luau::registerBuiltinGlobals(m_frontend, m_frontend.globals);
        std::ifstream in(setup.luaDefinitions, std::ios::binary);
        std::string definitions((std::istreambuf_iterator<char>(in)), {});
        if (ofEditor && !definitions.empty()) definitions += kEditorDefinitions;
        if (definitions.empty() || !m_frontend.loadDefinitionFile(m_frontend.globals, m_frontend.globals.globalScope, definitions, "@ayana", false).success) {
            m_notice = "The engine's Lua functions aren't known here: ayana.d.luau is missing";
        }
        Luau::freeze(m_frontend.globals.globalTypes);
        m_docs = docsOf(definitions);
    }

    const std::string& notice() const { return m_notice; }

    CodeAnswer answer(const CodeQuestion& q) {
        analyse(q.text);
        CodeAnswer a;
        switch (q.ask) {
        case CodeQuestion::Ask::Check: check(a); break;
        case CodeQuestion::Ask::Offers: offers(q, a); break;
        case CodeQuestion::Ask::Hover: hover(q, a); break;
        case CodeQuestion::Ask::Call: call(q, a); break;
        case CodeQuestion::Ask::Place: place(q, a); break;
        }
        return a;
    }

private:
    static Luau::FrontendOptions options() {
        Luau::FrontendOptions o;
        o.retainFullTypeGraphs = true;
        o.moduleTimeLimitSec = 3.0; // a script that takes longer gets what was found until then
        return o;
    }

    void analyse(const std::string& text) {
        if (m_analysed && text == m_text) return;
        m_text = text;
        m_added.clear();
        m_properties.clear();
        std::vector<std::pair<Luau::Position, std::string>> types;
        {
            Luau::Allocator allocator;
            Luau::AstNameTable names(allocator);
            const Luau::ParseResult parsed = Luau::Parser::parse(text.data(), text.size(), names, allocator);
            Untyped u;
            if (parsed.root) parsed.root->visit(&u);
            types = std::move(u.types);
            m_assigned = std::move(u.assigned);
            if (!u.properties.empty() || !parsed.root) m_properties = std::move(u.properties);
        }
        std::ranges::sort(types, [](const auto& x, const auto& y) { return x.first < y.first; });
        std::string with;
        with.reserve(text.size() + types.size() * 10);
        usize start = 0, next = 0; // of the line
        for (int line = 0; start <= text.size(); ++line) {
            const usize end = std::min(text.find('\n', start), text.size());
            usize done = start;
            int extra = 0;
            for (; next < types.size() && types[next].first.line == static_cast<unsigned>(line); ++next) {
                const usize to = std::min(start + types[next].first.column, end);
                with.append(text, done, to - done);
                with += types[next].second;
                done = to;
                m_added[line].push_back({static_cast<int>(to - start), static_cast<int>(types[next].second.size()), extra});
                extra += static_cast<int>(types[next].second.size());
            }
            with.append(text, done, end - done);
            if (end == text.size()) break;
            with += '\n';
            start = end + 1;
        }
        m_files.text = std::move(with);
        m_frontend.markDirty(kScript);
        m_result = m_frontend.check(kScript);
        m_analysed = true;
    }

    Luau::Position in(CodePos p) const { // from the script to what's analysed
        int column = p.column;
        if (const auto it = m_added.find(p.line); it != m_added.end())
            for (const Added& a : it->second)
                if (a.column < p.column) column += a.length;
        return {static_cast<unsigned>(p.line), static_cast<unsigned>(column)};
    }
    CodePos out(Luau::Position p) const {
        int column = static_cast<int>(p.column);
        if (const auto it = m_added.find(static_cast<int>(p.line)); it != m_added.end())
            for (const Added& a : std::views::reverse(it->second))
                if (static_cast<int>(p.column) > a.column + a.extra) {
                    column = std::max(static_cast<int>(p.column) - a.extra - a.length, a.column);
                    break;
                }
        return {static_cast<int>(p.line), column};
    }
    CodeRange out(const Luau::Location& l) const { return {out(l.begin), out(l.end)}; }

    std::string docOf(const std::optional<std::string>& symbol) const {
        if (!symbol) return {};
        const auto it = m_docs.find(*symbol);
        return it == m_docs.end() ? std::string() : it->second;
    }

    static std::string typeText(Luau::TypeId type) {
        Luau::ToStringOptions o;
        o.functionTypeArguments = true;
        o.hideTableKind = true;
        o.maxTableLength = 6;
        o.maxTypeLength = 160;
        return Luau::toString(Luau::follow(type), o);
    }
    static std::string signature(const std::string& name, const Luau::FunctionType& f, bool hideSelf) {
        Luau::ToStringOptions o;
        o.functionTypeArguments = true;
        o.hideTableKind = true;
        o.hideFunctionSelfArgument = hideSelf;
        o.maxTableLength = 6;
        std::string s = Luau::toStringNamedFunction(name, f, o);
        for (const std::string_view nothing : {": ()", " -> ()"}) // it gives nothing: said by saying nothing
            if (s.ends_with(nothing)) s.erase(s.size() - nothing.size());
        return s;
    }
    // A function, or the one there is when it may be nil.
    static const Luau::FunctionType* functionOf(Luau::TypeId type) {
        type = Luau::follow(type);
        if (const auto* f = Luau::get<Luau::FunctionType>(type)) return f;
        if (const auto* all = Luau::get<Luau::IntersectionType>(type))
            for (const Luau::TypeId part : all->parts)
                if (const auto* f = functionOf(part)) return f;
        return nullptr;
    }

    // Luau checks a script as if everything in it were said, and Ayana's scripts say little: most of what it finds is only a guess that
    // went wrong. What's shown is what's certain, whatever the script's own values turn out to be: a text that isn't Lua, a name that's
    // nowhere, and an engine function or object that hasn't got the name, or doesn't take the value.
    bool certain(const Luau::TypeErrorData& e) const {
        if (Luau::get_if<Luau::SyntaxError>(&e)) return true;
        if (const auto* s = Luau::get_if<Luau::UnknownSymbol>(&e)) return s->context == Luau::UnknownSymbol::Binding && !m_assigned.contains(s->name);
        if (const auto* p = Luau::get_if<Luau::UnknownProperty>(&e)) return !engineName(p->table).empty();
        if (const auto* p = Luau::get_if<Luau::PropertyAccessViolation>(&e)) return !engineName(p->table).empty();
        if (const auto* c = Luau::get_if<Luau::CountMismatch>(&e)) return c->context == Luau::CountMismatch::Arg;
        if (const auto* t = Luau::get_if<Luau::TypeMismatch>(&e)) {
            const auto wanted = plain(t->wantedType), given = plain(t->givenType);
            return wanted && given && *wanted != *given && *given != Luau::PrimitiveType::NilType && *wanted != Luau::PrimitiveType::NilType;
        }
        return false;
    }
    static std::string engineName(Luau::TypeId type) { // "Entity", "scene"; empty for what the script made
        type = Luau::follow(type);
        if (const auto* e = Luau::get<Luau::ExternType>(type)) return e->name;
        if (!type->documentationSymbol || !type->documentationSymbol->starts_with("@ayana/")) return {};
        return type->documentationSymbol->substr(type->documentationSymbol->rfind('/') + 1);
    }
    static bool hasName(Luau::TypeId type, const std::string& name) {
        const auto* e = Luau::get<Luau::ExternType>(Luau::follow(type));
        return e && Luau::lookupExternTypeProp(e, name);
    }
    static std::optional<Luau::PrimitiveType::Type> plain(Luau::TypeId type) {
        type = Luau::follow(type);
        if (const auto* p = Luau::get<Luau::PrimitiveType>(type)) return p->type;
        if (const auto* s = Luau::get<Luau::SingletonType>(type)) return Luau::get<Luau::BooleanSingleton>(s) ? Luau::PrimitiveType::Boolean : Luau::PrimitiveType::String;
        return std::nullopt;
    }

    void check(CodeAnswer& a) const {
        for (const Luau::TypeError& e : m_result.errors) {
            if (!certain(e.data)) continue;
            CodeProblem p;
            p.range = out(e.location);
            if (const auto* syntax = Luau::get_if<Luau::SyntaxError>(&e.data)) p.message = syntax->message;
            else if (const auto* unknown = Luau::get_if<Luau::UnknownSymbol>(&e.data)) p.message = "There's no \"" + unknown->name + "\" in this script or in Ayana";
            else if (const auto* missing = Luau::get_if<Luau::UnknownProperty>(&e.data)) p.message = "There's no \"" + missing->key + "\" in " + engineName(missing->table);
            else if (const auto* set = Luau::get_if<Luau::PropertyAccessViolation>(&e.data)) // also said of a name that isn't there
                p.message = hasName(set->table, set->key) ? "\"" + set->key + "\" can be read, but not changed" : "There's no \"" + set->key + "\" in " + engineName(set->table);
            else p.message = Luau::toString(e, Luau::TypeErrorToStringOptions{m_frontend.fileResolver});
            // Of "self.positon", the name that isn't there.
            const auto* none = Luau::get_if<Luau::UnknownProperty>(&e.data);
            const auto* fixed = Luau::get_if<Luau::PropertyAccessViolation>(&e.data);
            if (const int letters = static_cast<int>(none ? none->key.size() : fixed ? fixed->key.size() : 0); letters > 0 && p.range.to.column >= letters) p.range.from = {p.range.to.line, p.range.to.column - letters};
            if (std::ranges::none_of(a.problems, [&](const CodeProblem& o) { return o.range == p.range; })) a.problems.push_back(std::move(p));
        }
        std::ranges::sort(a.problems, [](const CodeProblem& x, const CodeProblem& y) { return x.range.from < y.range.from; });
    }

    void offers(const CodeQuestion& q, CodeAnswer& a) {
        // properties.: what the script itself says it has.
        const std::string& text = q.text;
        usize start = 0;
        for (int i = 0; i < q.at.line && start != std::string::npos; ++i) start = text.find('\n', start) + 1;
        std::string_view before = std::string_view(text).substr(start, static_cast<usize>(q.at.column));
        while (!before.empty() && isWordByte(before.back())) before.remove_suffix(1);
        if (before.ends_with("properties.") && (before.size() == 11 || !isWordByte(before[before.size() - 12]))) {
            for (const auto& [name, type] : m_properties) a.offers.push_back({.name = name, .detail = type});
            return;
        }
        if ((before.empty() || before == "function ") && !m_ofEditor)
            for (const Called& f : kCalled)
                if (!m_assigned.contains(f.name))
                    a.offers.push_back({.name = f.name, .insert = std::string(before.empty() ? "function " : "") + f.name + "(" + f.takes + ")\n\t$0\nend", .detail = std::string("function(") + f.takes + ")", .doc = f.doc, .kind = CodeToken::Function});
        Luau::AutocompleteResult r = Luau::autocomplete(m_frontend, kScript, in(q.at), [](auto&&...) { return std::nullopt; });
        for (const auto& [name, e] : r.entryMap) {
            using K = Luau::AutocompleteEntryKind;
            if (e.kind == K::GeneratedFunction || e.kind == K::RequirePath || e.kind == K::HotComment || e.kind == K::String) continue;
            if (e.wrongIndexType && !e.replaceDotWithColon) continue;
            CodeOffer o;
            o.name = name;
            o.doc = docOf(e.documentationSymbol);
            if (e.kind == K::Keyword) o.kind = name == "nil" || name == "true" || name == "false" ? CodeToken::Constant : CodeToken::Keyword;
            else if (e.kind == K::Type || e.kind == K::Module) o.kind = CodeToken::Type;
            else if (e.type) {
                if (const Luau::FunctionType* f = functionOf(*e.type)) {
                    o.kind = CodeToken::Function;
                    o.call = true;
                    o.detail = signature("", *f, e.indexedWithSelf || e.replaceDotWithColon);
                } else {
                    o.detail = typeText(*e.type);
                }
            }
            o.colon = e.replaceDotWithColon;
            a.offers.push_back(std::move(o));
        }
    }

    // "scene.find" as it's written there.
    static std::string nameOf(const Luau::AstExpr* e) {
        if (const auto* g = e->as<Luau::AstExprGlobal>()) return g->name.value;
        if (const auto* l = e->as<Luau::AstExprLocal>()) return l->local->name.value;
        if (const auto* i = e->as<Luau::AstExprIndexName>()) {
            const std::string of = nameOf(i->expr);
            return (of.empty() ? std::string() : of + i->op) + i->index.value;
        }
        return {};
    }

    void hover(const CodeQuestion& q, CodeAnswer& a) {
        const Luau::SourceModule* source = m_frontend.getSourceModule(kScript);
        const Luau::ModulePtr module = m_frontend.moduleResolver.getModule(kScript);
        if (!source || !module) return;
        const Luau::Position p = in(q.at);
        Luau::ExprOrLocal here = Luau::findExprOrLocalAtPosition(*source, p);
        const auto type = Luau::findTypeAtPosition(*module, *source, p);
        if (!type) return;
        std::string name;
        if (Luau::AstExpr* e = here.getExpr()) name = nameOf(e);
        else if (here.getLocal()) name = here.getLocal()->name.value;
        if (name.empty()) return; // a number, a text: nothing to say
        const Luau::FunctionType* f = functionOf(*type);
        a.title = f ? signature(name, *f, name.find(':') != std::string::npos) : name + ": " + typeText(*type);
        a.doc = docOf(Luau::getDocumentationSymbolAtPosition(*source, *module, p));
    }

    void call(const CodeQuestion& q, CodeAnswer& a) {
        const Luau::SourceModule* source = m_frontend.getSourceModule(kScript);
        const Luau::ModulePtr module = m_frontend.moduleResolver.getModule(kScript);
        if (!source || !module) return;
        const Luau::Position p = in(q.at);
        const std::vector<Luau::AstNode*> around = Luau::findAstAncestryOfPosition(*source, p);
        for (Luau::AstNode* n : std::views::reverse(around)) {
            if (n->is<Luau::AstExprFunction>()) return; // inside a function that's given to the call
            auto* c = n->as<Luau::AstExprCall>();
            if (!c || p <= c->func->location.end) continue;
            const Luau::TypeId* type = module->astTypes.find(c->func);
            const Luau::FunctionType* f = type ? functionOf(*type) : nullptr;
            if (!f) return;
            a.title = signature(nameOf(c->func), *f, c->self);
            a.params = paramsIn(a.title);
            const auto* member = c->func->as<Luau::AstExprIndexName>();
            a.doc = docOf(Luau::getDocumentationSymbolAtPosition(*source, *module, member ? member->indexLocation.begin : c->func->location.begin));
            a.param = 0;
            for (const Luau::AstExpr* arg : c->args)
                if (arg->location.end < p && commaBetween(arg->location.end, p)) ++a.param;
            return;
        }
    }
    bool commaBetween(Luau::Position from, Luau::Position to) const {
        std::istringstream lines(m_files.text);
        std::string line;
        for (unsigned i = 0; i <= to.line && std::getline(lines, line); ++i) {
            if (i < from.line) continue;
            const usize begin = i == from.line ? from.column : 0, end = i == to.line ? std::min<usize>(to.column, line.size()) : line.size();
            if (begin < end && std::string_view(line).substr(begin, end - begin).find(',') != std::string_view::npos) return true;
        }
        return false;
    }

    void place(const CodeQuestion& q, CodeAnswer& a) {
        const Luau::SourceModule* source = m_frontend.getSourceModule(kScript);
        const Luau::ModulePtr module = m_frontend.moduleResolver.getModule(kScript);
        if (!source || !module) return;
        const Luau::Position p = in(q.at);
        if (Luau::getDocumentationSymbolAtPosition(*source, *module, p)) {
            a.doc = "This is part of Ayana";
            return;
        }
        Luau::ExprOrLocal here = Luau::findExprOrLocalAtPosition(*source, p);
        const auto to = [&](const Luau::Location& l) {
            a.place = q.file;
            a.placeAt = out(l.begin);
        };
        if (here.getLocal()) return to(here.getLocal()->location);
        Luau::AstExpr* e = here.getExpr();
        if (!e) return;
        if (const auto* l = e->as<Luau::AstExprLocal>()) return to(l->local->location);
        if (const auto* g = e->as<Luau::AstExprGlobal>()) {
            // Where the script gives the name something for the first time.
            struct First final : Luau::AstVisitor {
                std::string_view name;
                std::optional<Luau::Location> found;
                void look(const Luau::AstExpr* e) {
                    const auto* g = e->as<Luau::AstExprGlobal>();
                    if (!found && g && name == g->name.value) found = g->location;
                }
                bool visit(Luau::AstStatFunction* s) override {
                    look(s->name);
                    return true;
                }
                bool visit(Luau::AstStatAssign* s) override {
                    for (const Luau::AstExpr* v : s->vars) look(v);
                    return true;
                }
            } first;
            first.name = g->name.value;
            source->root->visit(&first);
            if (first.found) return to(*first.found);
        }
        if (const auto* i = e->as<Luau::AstExprIndexName>())
            if (const auto of = Luau::findTypeAtPosition(*module, *source, i->expr->location.begin))
                if (const auto* table = Luau::get<Luau::TableType>(Luau::follow(*of)))
                    if (const auto it = table->props.find(i->index.value); it != table->props.end() && it->second.location) to(*it->second.location);
    }

    Files m_files;
    Configs m_configs;
    Luau::Frontend m_frontend;
    Luau::CheckResult m_result;
    std::string m_text, m_notice;
    bool m_ofEditor = false, m_analysed = false;
    std::map<int, std::vector<Added>> m_added;
    std::map<std::string, std::string> m_properties;
    std::set<std::string> m_assigned;
    std::unordered_map<std::string, std::string> m_docs;
};

// A game's scripts, and those that extend the editor: each has functions that the other doesn't.
class LuaHelper final : public CodeHelper {
public:
    explicit LuaHelper(const CodeHelpSetup& setup) : m_setup(setup) {}
    std::string notice() const override { return m_last ? m_last->notice() : std::string(); }
    std::optional<CodeAnswer> answer(const CodeQuestion& q, const std::function<bool()>&) override {
        const fs::path inside = q.file.lexically_relative(m_setup.project);
        const bool ofEditor = !inside.empty() && std::ranges::find(inside, fs::path("Editor")) != inside.end() && *inside.begin() != "Assets";
        auto& scripts = m_scripts[ofEditor ? 1 : 0];
        if (!scripts) scripts = std::make_unique<LuaScripts>(m_setup, ofEditor);
        m_last = scripts.get();
        return scripts->answer(q);
    }

private:
    CodeHelpSetup m_setup;
    std::unique_ptr<LuaScripts> m_scripts[2];
    const LuaScripts* m_last = nullptr;
};

} // namespace

std::unique_ptr<CodeHelper> makeLuaHelper(const CodeHelpSetup& setup) { return std::make_unique<LuaHelper>(setup); }

} // namespace ayana::editor
