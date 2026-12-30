// The Code panel's help while a script is written (TODO 8.2, D-420): the list at the cursor, what a call takes, what's under the mouse,
// what's wrong, and going to where a name was made. The answers come from code/CodeHelp, the same way for Lua, C# and C++.

#include "CodePanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/core/Paths.h>
#include <ayana/reflect/Registry.h>
#if defined(AYANA_HAS_DOTNET)
#include <ayana/dotnet/CSharpScripts.h>
#endif
#include <ayana/scripting/NativeModule.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <set>

namespace ayana::editor {

namespace fs = std::filesystem;
using Ask = CodeQuestion::Ask;

namespace {

usize at(int i) { return static_cast<usize>(i); }

constexpr int kRows = 9;
constexpr float kWide = 520.0f;

ImU32 nameColor(CodeToken t) {
    const ThemeColors& c = colors();
    switch (t) {
    case CodeToken::Keyword: return c.codeKeyword.u32();
    case CodeToken::Constant: return c.codeConstant.u32();
    case CodeToken::Type: return c.codeType.u32();
    case CodeToken::Function: return c.codeFunction.u32();
    case CodeToken::String: return c.codeString.u32();
    default: return c.textPrimary.u32();
    }
}

CodeToken tokenAt(const std::vector<CodeSpan>& spans, int column) { // of the letter before it
    for (const CodeSpan& s : spans)
        if (s.from < column && s.to >= column) return s.token;
    return CodeToken::Plain;
}

// A card beside the text, in a menu's colors, that doesn't take the keyboard.
bool beginCard(const char* id, ImVec2 at, ImVec2 pivot, ImGuiWindowFlags more) {
    const HubColors& h = hubColors();
    ImGui::SetNextWindowPos(at, ImGuiCond_Always, pivot);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, h.menu.u32());
    ImGui::PushStyleColor(ImGuiCol_PopupBg, h.menu.u32()); // as a tooltip has it
    ImGui::PushStyleColor(ImGuiCol_Border, h.menuBorder.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 6.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, metrics().radiusInput);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {8.0f, 8.0f});
    const bool open = ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking | more);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(3);
    if (open) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    return open;
}

void wrappedText(ImFont* font, float size, const std::string& s, ImU32 color, float wide) {
    ImGui::PushFont(font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wide);
    ImGui::TextUnformatted(s.data(), s.data() + s.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace

// --- Asking ---

void CodePanel::setUpHelp(EditorContext& ctx) {
    if (!ctx.project || m_help.current().project == ctx.project->root) return;
    CodeHelpSetup s;
    s.project = ctx.project->root;
    s.luaDefinitions = installedData().empty() ? fs::path(AYANA_LUA_DEFINITIONS) : installedData() / "ayana.d.luau";
#if defined(AYANA_HAS_DOTNET)
    s.managed = dotnet::managedFolder();
    s.dotnet = findTool({}, "dotnet");
#endif
    s.moduleSdk = scripting::moduleSdk();
    if (const std::string clangd = findTool({}, "clangd"); clangd != "clangd") s.clangd = clangd; // else there's none
    m_help.setup(std::move(s));
}

void CodePanel::ask(File& f, Ask what, CodePos p) {
    if (!CodeHelp::knows(languageForHelp(f)) || m_help.current().project.empty()) return;
    m_help.ask({.ask = what, .language = f.text.language(), .file = f.path, .text = f.text.text({{0, 0}, f.text.end()}), .at = p, .state = f.text.state()});
}

void CodePanel::takeAnswers(EditorContext& ctx) {
    File* f = shown();
    if (f && f->asked != f->text.state() && ImGui::GetTime() - m_typed > 0.3) { // once one stops typing
        f->asked = f->text.state();
        if (CodeHelp::knows(languageForHelp(*f))) ask(*f, Ask::Check, {});
        else f->problems.clear();
    }
    for (CodeAnswer& a : m_help.take()) {
        const auto it = std::ranges::find_if(m_files, [&](const auto& o) { return o->path == a.file; });
        if (it == m_files.end()) continue;
        File& of = **it;
        if (a.ask == Ask::Check) {
            if (a.state == of.text.state()) of.problems = std::move(a.problems);
            continue;
        }
        if (&of != f) continue; // another file is shown by now
        const CodePos head = f->text.main().head;
        if (a.ask == Ask::Offers) {
            // What was typed since, letters of the same word, only makes the list shorter.
            if (!m_offers.open || m_offers.names || a.at.line != head.line || a.at < m_offers.from || head < a.at) continue;
            m_offers.all = std::move(a.offers);
            sortOffers(*f);
        } else if (a.ask == Ask::Call) {
            if (a.state != f->text.state() || a.at != head) continue;
            const CodePos where = m_call.title.empty() || m_call.at.line != head.line ? head : m_call.at;
            m_call = {std::move(a.title), std::move(a.doc), std::move(a.params), a.param, where};
        } else if (a.ask == Ask::Hover) {
            if (a.at != m_hover.at || a.state != f->text.state()) continue;
            m_hover.title = std::move(a.title);
            m_hover.doc = std::move(a.doc);
        } else {
            goToPlace(ctx, a);
            break; // another file may be shown now
        }
    }
}

void CodePanel::goToPlace(EditorContext& ctx, const CodeAnswer& a) {
    if (a.place.empty()) {
        m_helpNote = a.doc;
        m_helpNoteUntil = ImGui::GetTime() + 4.0;
        return;
    }
    if (!openFile(a.place, static_cast<u32>(a.placeAt.line) + 1, static_cast<u32>(a.placeAt.column) + 1)) return;
    // What isn't the project's isn't for changing: the engine's headers.
    const fs::path inside = shown()->path.lexically_relative(ctx.project ? ctx.project->root : fs::path());
    shown()->readOnly = inside.empty() || *inside.begin() == "..";
}

void CodePanel::nextProblem(File& f) {
    if (f.problems.empty()) return;
    const CodePos here = f.text.main().head;
    const auto next = std::ranges::find_if(f.problems, [&](const CodeProblem& p) { return p.range.from > here; });
    const CodeProblem& p = next == f.problems.end() ? f.problems.front() : *next;
    f.text.setCursor(f.text.clamp(p.range.from));
    changed(f);
    f.center = true;
    m_helpNote = p.message;
    m_helpNoteUntil = ImGui::GetTime() + 8.0;
}

void CodePanel::closeHelp() {
    m_offers.open = false;
    m_call = {};
    m_hover = {};
    m_offersFocused = false;
}

// --- The list ---

std::vector<std::string> CodePanel::offered() const {
    std::vector<std::string> names;
    if (m_offers.open)
        for (const usize i : m_offers.shown) names.push_back(m_offers.all[i].name);
    return names;
}

void CodePanel::typedForHelp(EditorContext& ctx, File& f, const std::string& typed, bool moved) {
    CodeBuffer& t = f.text;
    m_hover = {};
    if (t.cursors().size() > 1 || t.main().selects() || !CodeHelp::knows(t.language())) return closeHelp();
    const CodePos head = t.main().head;
    const std::string& line = t.lines()[at(head.line)];

    // What a call takes: from its "(", for as long as the cursor is in it.
    const bool begins = typed.ends_with('(') || typed.ends_with(',');
    if (begins || !m_call.title.empty()) {
        if (!m_call.title.empty() && head.line != m_call.at.line && moved) m_call = {};
        else ask(f, Ask::Call, head);
    }

    if (m_offers.open) {
        const bool left = head.line != m_offers.from.line || head < m_offers.from || (moved && typed.empty() && head == m_offers.from);
        const std::string_view word = left ? std::string_view() : std::string_view(line).substr(at(m_offers.from.column), at(head.column - m_offers.from.column));
        const bool ended = m_offers.names ? word.find_first_of("\"'") != std::string_view::npos : !std::ranges::all_of(word, isWordByte);
        if (left || ended) m_offers.open = false;
        else if (f.text.language() == CodeLanguage::Cpp && !m_offers.names && !typed.empty()) ask(f, Ask::Offers, head); // clangd gives a part of a long list
        if (m_offers.open) return sortOffers(f);
    }
    if (typed.empty()) return;
    const char last = typed.back();
    const bool begun = isWordByte(last) && (typed.size() > 1 || head.column < 2 || !isWordByte(line[at(head.column) - 2]));
    if (begun && std::isdigit(static_cast<unsigned char>(last))) return;
    if (begun || last == '.' || last == ':' || last == '>' || last == '"' || last == '\'' || last == '/') openOffers(ctx, f, false);
}

void CodePanel::openOffers(EditorContext& ctx, File& f, bool wanted) {
    CodeBuffer& t = f.text;
    const CodePos head = t.main().head;
    const std::string& line = t.lines()[at(head.line)];
    m_offers = {};
    if (const auto place = textPlaceAt(t.lines(), f.colors, head)) { // the name of something in the project
        m_names = {};
        if (ctx.scene) {
            std::set<std::string> names, tags;
            for (const scene::EntityId e : ctx.scene->all()) {
                names.insert(ctx.scene->info(e).name);
                if (!ctx.scene->info(e).tag.empty()) tags.insert(ctx.scene->info(e).tag);
            }
            m_names.objects.assign(names.begin(), names.end());
            m_names.tags.assign(tags.begin(), tags.end());
        }
        for (const reflect::TypeInfo* type : reflect::registry().components())
            if (!type->attributes.flag("Hidden")) m_names.components.emplace_back(type->name);
        if (ctx.assets)
            for (const assets::AssetInfo* a : ctx.assets->all()) {
                if (a->type == assets::AssetType::Folder) continue;
                m_names.assets.push_back(a->path);
                if (a->type == assets::AssetType::Scene) m_names.scenes.push_back(a->path);
                else if (assets::isPrefabLike(a->type)) m_names.prefabs.push_back(a->path);
                else if (a->type == assets::AssetType::Audio) m_names.sounds.push_back(a->path);
                else if (a->type == assets::AssetType::Material) m_names.materials.push_back(a->path);
            }
        if (ctx.project) {
            for (const assets::InputActionSetting& a : ctx.project->inputActions) m_names.actions.push_back(a.name);
            for (const std::string& l : ctx.project->layerNames)
                if (!l.empty()) m_names.layers.push_back(l);
        }
        const std::vector<std::string>* names = namesFor(m_names, *place);
        if (!names || names->empty()) return;
        m_offers.open = m_offers.names = true;
        m_offers.from = place->inside.from;
        for (const std::string& n : *names) m_offers.all.push_back({.name = n, .kind = CodeToken::String});
        return sortOffers(f);
    }
    const CodeToken in = tokenAt(f.colors.of(t.lines(), head.line), head.column);
    if (in == CodeToken::Comment || in == CodeToken::String || (in == CodeToken::Number && !wanted)) return;
    CodePos from = head;
    while (from.column > 0 && isWordByte(line[at(from.column) - 1])) --from.column;
    const char before = from.column > 0 ? line[at(from.column) - 1] : ' ';
    if (from == head && !wanted) { // after what has names inside
        const bool arrow = before == '>' && head.column > 1 && line[at(head.column) - 2] == '-' && t.language() == CodeLanguage::Cpp;
        const bool scope = before == ':' && (t.language() == CodeLanguage::Lua || (t.language() == CodeLanguage::Cpp && head.column > 1 && line[at(head.column) - 2] == ':'));
        if (before != '.' && !arrow && !scope) return;
    }
    m_offers.open = true;
    m_offers.from = from;
    ask(f, Ask::Offers, head);
}

void CodePanel::sortOffers(File& f) {
    const CodePos head = f.text.main().head;
    const std::string& line = f.text.lines()[at(head.line)];
    if (head < m_offers.from || head.line != m_offers.from.line) {
        m_offers.open = false;
        return;
    }
    m_offers.typed = line.substr(at(m_offers.from.column), at(head.column - m_offers.from.column));
    std::vector<std::pair<int, usize>> found;
    for (usize i = 0; i < m_offers.all.size(); ++i)
        if (const int score = offerScore(m_offers.all[i].name, m_offers.typed)) found.emplace_back(score - (m_offers.all[i].kind == CodeToken::Keyword ? 1 : 0), i);
    std::ranges::stable_sort(found, [&](const auto& x, const auto& y) { return x.first != y.first ? x.first > y.first : m_offers.all[x.second].name < m_offers.all[y.second].name; });
    m_offers.shown.clear();
    for (const auto& [score, i] : found)
        if (m_offers.shown.size() < 200) m_offers.shown.push_back(i);
    m_offers.chosen = 0;
    m_offers.follow = true;
}

bool CodePanel::offerKeys(File& f) {
    if (!m_offers.open || m_offers.shown.empty()) {
        if (!m_call.title.empty() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            m_call = {};
            return true;
        }
        return false;
    }
    const auto pressed = [](ImGuiKey k) { return ImGui::IsKeyChordPressed(k, ImGuiInputFlags_Repeat); };
    const int n = static_cast<int>(m_offers.shown.size());
    const auto go = [&](int to) {
        m_offers.chosen = to;
        m_offers.follow = true;
        return true;
    };
    if (pressed(ImGuiKey_DownArrow)) return go((m_offers.chosen + 1) % n);
    if (pressed(ImGuiKey_UpArrow)) return go((m_offers.chosen + n - 1) % n);
    if (pressed(ImGuiKey_PageDown)) return go(std::min(m_offers.chosen + kRows, n - 1));
    if (pressed(ImGuiKey_PageUp)) return go(std::max(m_offers.chosen - kRows, 0));
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        m_offers.open = false;
        return true;
    }
    const bool enter = pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter);
    if (enter || pressed(ImGuiKey_Tab)) {
        const CodeOffer& o = m_offers.all[m_offers.shown[at(m_offers.chosen)]];
        if (enter && o.text() == m_offers.typed && !m_offers.names) { // it's written already ("end"): Return goes to the next line
            m_offers.open = false;
            return false;
        }
        accept(f, at(m_offers.chosen));
        return true;
    }
    return false;
}

void CodePanel::accept(File& f, usize which) {
    if (which >= m_offers.shown.size() || f.readOnly) return;
    const CodeOffer o = m_offers.all[m_offers.shown[which]];
    CodeBuffer& t = f.text;
    CodeRange range{m_offers.from, t.main().head};
    const std::string& line = t.lines()[at(range.from.line)];
    std::string text;
    if (m_offers.names) { // all that's between the quotes
        if (const auto place = textPlaceAt(t.lines(), f.colors, range.to)) range.to = std::max(range.to, place->inside.to);
    } else if (o.colon && range.from.column > 0 && line[at(range.from.column) - 1] == '.') {
        --range.from.column;
        text = ":";
    }
    // Lines further in than this one; "$0" is where the cursor goes.
    const std::string in = line.substr(0, line.find_first_not_of(" \t") == std::string::npos ? at(m_offers.from.column) : std::min(line.find_first_not_of(" \t"), at(m_offers.from.column)));
    const std::string further = in.find('\t') != std::string::npos ? "\t" : std::string(at(t.tabWidth()), ' ');
    for (const char c : o.text()) {
        if (c == '\t') text += further;
        else text += c;
        if (c == '\n') text += in;
    }
    const char next = at(range.to.column) < line.size() ? line[at(range.to.column)] : ' ';
    const usize takesAt = o.detail.find('('); // "(name: string) -> ()": the first is what it takes
    const bool takes = takesAt == std::string::npos || takesAt + 1 >= o.detail.size() || o.detail[takesAt + 1] != ')';
    const bool call = o.call && next != '(' && !m_offers.names;
    if (call) text += takes ? "($0)" : "()";
    const usize cursor = text.find("$0");
    if (cursor != std::string::npos) text.erase(cursor, 2);
    t.replace(range, text);
    if (cursor != std::string::npos) {
        CodePos p = range.from;
        for (usize i = 0; i < cursor; ++i) {
            if (text[i] == '\n') p = {p.line + 1, 0};
            else ++p.column;
        }
        t.setCursor(p);
    }
    m_offers.open = false;
    m_foundOf = nullptr;
    m_call = {};
    changed(f);
    if (call && takes) ask(f, Ask::Call, t.main().head);
}

// --- Drawing ---

void CodePanel::drawOffers(File& f, ImVec2 where, float row) {
    m_offersFocused = false;
    if (!m_offers.open || m_offers.shown.empty()) return;
    const usize count = m_offers.shown.size();
    if (count == 1 && m_offers.all[m_offers.shown[0]].text() == m_offers.typed && !m_offers.all[m_offers.shown[0]].call) return; // it's written
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float high = std::round(m.fontMono * 1.8f), list = high * static_cast<float>(std::min<usize>(count, kRows));
    const CodeOffer& chosen = m_offers.all[m_offers.shown[at(m_offers.chosen)]];
    const float said = chosen.doc.empty() ? 0.0f : std::min(ImGui::CalcTextSize(chosen.doc.c_str(), nullptr, false, kWide - 16.0f).y, 80.0f) + 10.0f;
    const ImGuiViewport* v = ImGui::GetWindowViewport();
    const bool above = where.y + row + list + 110.0f > v->Pos.y + v->Size.y && where.y - v->Pos.y > list + 110.0f;
    const float x = std::clamp(where.x - 8.0f, v->Pos.x + 4.0f, std::max(v->Pos.x + 4.0f, v->Pos.x + v->Size.x - kWide - 4.0f));
    ImGui::SetNextWindowSize({kWide, list + said + 12.0f});
    if (beginCard("##codeOffers", {x, above ? where.y - 2.0f : where.y + row + 2.0f}, {0.0f, above ? 1.0f : 0.0f}, 0)) {
        ui::debugRect("code.offers", ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + kWide, ImGui::GetWindowPos().y + list + said + 12.0f});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
        ImGui::BeginChild("##rows", {0.0f, list}, ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | (count <= kRows ? ImGuiWindowFlags_NoScrollbar : 0));
        ImGui::PopStyleVar();
        if (m_offers.follow) {
            const float y = static_cast<float>(m_offers.chosen) * high, seen = ImGui::GetScrollY();
            if (y < seen) ImGui::SetScrollY(y);
            else if (y + high > seen + list) ImGui::SetScrollY(y + high - list);
            m_offers.follow = false;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float wide = ImGui::GetContentRegionAvail().x;
        usize taken = SIZE_MAX;
        for (usize i = 0; i < count; ++i) {
            const CodeOffer& o = m_offers.all[m_offers.shown[i]];
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::InvisibleButton("##row", {wide, high})) taken = i;
            const bool over = ImGui::IsItemHovered();
            ui::debugRect("code.offer." + o.name);
            ImGui::PopID();
            ImGui::SetCursorScreenPos({p.x, p.y + high});
            if (!ImGui::IsRectVisible(p, {p.x + wide, p.y + high})) continue;
            if (static_cast<int>(i) == m_offers.chosen || over) dl->AddRectFilled(p, {p.x + wide, p.y + high}, (static_cast<int>(i) == m_offers.chosen ? c.codeSelection : c.bgHover).u32(), m.radiusSmall);
            const float ty = std::round(p.y + (high - m.fontMono) * 0.5f - 1.0f), nameWide = ui::textSize(fonts().mono, m.fontMono, o.name).x;
            ui::drawText(dl, fonts().mono, m.fontMono, {p.x + 6.0f, ty}, nameColor(o.kind), o.name);
            const float from = std::max(p.x + 6.0f + nameWide + 16.0f, p.x + wide * 0.36f);
            dl->PushClipRect({from, p.y}, {p.x + wide - 4.0f, p.y + high}, true);
            ui::drawText(dl, fonts().mono, m.fontCaption, {from, ty + 1.0f}, c.textMuted.u32(), o.detail);
            dl->PopClipRect();
        }
        ImGui::Dummy({0.0f, 0.0f});
        ImGui::EndChild();
        if (!chosen.doc.empty()) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine({p.x, p.y + 1.0f}, {p.x + kWide - 16.0f, p.y + 1.0f}, hubColors().menuLine.u32());
            ImGui::SetCursorScreenPos({p.x, p.y + 6.0f});
            wrappedText(fonts().regular, m.fontCaption, chosen.doc, c.textSecondary.u32(), kWide - 16.0f);
        }
        m_offersFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        if (m_offersFocused) m_focusText = true; // a click in the list: writing goes on in the text
        if (taken != SIZE_MAX) accept(f, taken);
    }
    ImGui::End();
}

void CodePanel::drawCall(ImVec2 where, float row) {
    if (m_call.title.empty()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImGuiViewport* v = ImGui::GetWindowViewport();
    const float x = std::clamp(where.x, v->Pos.x + 4.0f, std::max(v->Pos.x + 4.0f, v->Pos.x + v->Size.x - kWide));
    const bool above = where.y - v->Pos.y > 90.0f;
    if (beginCard("##codeCall", {x, above ? where.y - 3.0f : where.y + row + 3.0f}, {0.0f, above ? 1.0f : 0.0f}, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs)) {
        // On as many lines as it takes, between what it takes; the one that's being written stands out.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 pen = p;
        float widest = 0.0f;
        const auto write = [&](int from, int to, bool now) {
            const std::string part = m_call.title.substr(at(from), at(to - from));
            const float wide = ui::textSize(fonts().mono, m.fontMono, part).x;
            if (pen.x > p.x && pen.x + wide > p.x + kWide - 20.0f) pen = {p.x + 16.0f, pen.y + m.fontMono * 1.6f};
            if (now) dl->AddRectFilled({pen.x - 2.0f, pen.y - 1.0f}, {pen.x + wide + 2.0f, pen.y + m.fontMono * 1.35f}, c.codeSelection.u32(), 2.0f);
            ui::drawText(dl, fonts().mono, m.fontMono, pen, (now ? c.textPrimary : c.textSecondary).u32(), part);
            pen.x += wide;
            widest = std::max(widest, pen.x - p.x);
        };
        int done = 0;
        for (usize i = 0; i < m_call.params.size(); ++i) {
            write(done, m_call.params[i].first, false);
            write(m_call.params[i].first, m_call.params[i].second, static_cast<int>(i) == m_call.param);
            done = m_call.params[i].second;
        }
        write(done, static_cast<int>(m_call.title.size()), false);
        ImGui::Dummy({widest, pen.y - p.y + m.fontMono * 1.4f});
        if (!m_call.doc.empty()) wrappedText(fonts().regular, m.fontCaption, m_call.doc, c.textSecondary.u32(), std::max(widest, 300.0f));
        ui::debugRect("code.call", ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y});
    }
    ImGui::End();
}

void CodePanel::drawHover(File& f, CodePos under, bool over) {
    const double now = ImGui::GetTime();
    if (!over || ImGui::GetIO().MouseDown[0] || m_offers.open) {
        m_hover = {};
        return;
    }
    if (under != m_hover.at) {
        const bool beside = m_hover.asked && now - m_hover.since > 0.35 && under.line == m_hover.at.line; // from one letter of a name to the next
        std::string title = beside ? m_hover.title : std::string(), doc = beside ? m_hover.doc : std::string();
        const std::string& line = f.text.lines()[at(under.line)];
        bool same = beside;
        for (int i = std::min(under.column, m_hover.at.column); same && i < std::max(under.column, m_hover.at.column); ++i) same = at(i) < line.size() && isWordByte(line[at(i)]);
        m_hover = {same ? title : "", same ? doc : "", under, same ? m_hover.since : now, same};
    }
    if (now - m_hover.since < 0.35) return;
    const CodeProblem* wrong = nullptr;
    for (const CodeProblem& p : f.problems)
        if (under >= p.range.from && under <= p.range.to && (!wrong || p.error)) wrong = &p;
    if (!m_hover.asked) {
        m_hover.asked = true;
        const std::string& line = f.text.lines()[at(under.line)];
        const CodeToken in = tokenAt(f.colors.of(f.text.lines(), under.line), under.column + 1);
        if (at(under.column) < line.size() && isWordByte(line[at(under.column)]) && in != CodeToken::Comment && in != CodeToken::String) ask(f, Ask::Hover, under);
    }
    if (!wrong && m_hover.title.empty()) return;
    if (!ImGui::BeginTooltip()) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (wrong) wrappedText(fonts().regular, m.fontCaption + 1.0f, wrong->message, (wrong->error ? c.statusError : c.statusWarning).u32(), 420.0f);
    if (!m_hover.title.empty()) wrappedText(fonts().mono, m.fontMono, m_hover.title, c.textPrimary.u32(), 460.0f);
    if (!m_hover.doc.empty()) wrappedText(fonts().regular, m.fontCaption + 1.0f, m_hover.doc, c.textSecondary.u32(), 420.0f);
    ui::debugRect("code.hover");
    ImGui::EndTooltip();
}

} // namespace ayana::editor
