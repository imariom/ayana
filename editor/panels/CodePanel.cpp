#include "CodePanel.h"
#include "FileSystemPanel.h"

#include "GraphParts.h"

#include "../app/CodeTheme.h"
#include "../app/Icons.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

namespace ayana::editor {

namespace fs = std::filesystem;
using Step = CodeBuffer::Step;

namespace {

constexpr std::uintmax_t kLargest = 4 * 1024 * 1024; // bytes
constexpr float kPad = 10.0f, kFoldWidth = 14.0f, kLogo = 15.0f, kTabTop = 4.0f;

usize at(int i) { return static_cast<usize>(i); }

std::optional<std::string> readAll(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// Letters lie on a grid: a tab goes to its next stop, and every other letter takes one place.
int placeOf(std::string_view line, int column, int tab) {
    int n = 0;
    for (int i = 0; i < column && at(i) < line.size(); ++i) {
        if (line[at(i)] == '\t') n += tab - n % tab;
        else if ((static_cast<unsigned char>(line[at(i)]) & 0xC0) != 0x80) ++n;
    }
    return n;
}
int columnAt(std::string_view line, float place, int tab) { // the letter whose left edge is nearest
    int n = 0;
    usize i = 0;
    while (i < line.size()) {
        const int wide = line[i] == '\t' ? tab - n % tab : 1;
        if (static_cast<float>(n) + static_cast<float>(wide) * 0.5f > place) break;
        n += wide;
        ++i;
        while (i < line.size() && (static_cast<unsigned char>(line[i]) & 0xC0) == 0x80) ++i;
    }
    return static_cast<int>(i);
}

bool pressed(ImGuiKeyChord chord) { return ImGui::IsKeyChordPressed(chord, ImGuiInputFlags_Repeat); }

} // namespace

// The kind of file, as a picture: a planet with its moon for Lua, a badge with its letters for C# and C++, and the FileSystem panel's for the rest.
void CodePanel::drawLogo(ImDrawList* dl, const std::string& name, ImVec2 center) {
    const FileSystemPanel::FileIcon icon = FileSystemPanel::iconFor(name);
    if (!icon.label) return ui::drawIcon(dl, icon.icon, center, kLogo - 1.0f, icon.color);
    const ImU32 on = colors().bgInput.u32(); // what's cut out of it
    if (codeLanguageOf(name) == CodeLanguage::Lua) {
        const ImVec2 planet{center.x - 0.8f, center.y + 0.8f};
        dl->AddCircleFilled(planet, 5.8f, icon.color, 32);
        dl->AddCircleFilled({planet.x + 2.1f, planet.y - 2.1f}, 1.8f, on, 24);
        dl->AddCircleFilled({center.x + 5.6f, center.y - 5.6f}, 1.7f, icon.color, 24);
        return;
    }
    dl->AddNgonFilled(center, kLogo * 0.54f, icon.color, 6);
    const std::string_view label = icon.label;
    const float size = label.size() > 2 ? 6.5f : 8.0f;
    const ImVec2 room = ui::textSize(fonts().semibold, size, label);
    ui::drawText(dl, fonts().semibold, size, {center.x - room.x * 0.5f, center.y - room.y * 0.5f}, on, label);
}

Color CodePanel::tokenColor(CodeToken t) {
    const CodePalette& k = codeColors();
    switch (t) {
    case CodeToken::Keyword: return k.keyword;
    case CodeToken::Constant: return k.constant;
    case CodeToken::Type: return k.type;
    case CodeToken::Function: return k.function;
    case CodeToken::String: return k.string;
    case CodeToken::Number: return k.number;
    case CodeToken::Comment: return k.comment;
    case CodeToken::Directive: return k.directive;
    case CodeToken::Plain: break;
    }
    return k.text;
}

float CodePanel::textTop(ImFont* font, float size, float middle) {
    const ImFontGlyph* zero = font->GetFontBaked(size)->FindGlyph('0');
    return std::round(middle - (zero ? (zero->Y0 + zero->Y1) * 0.5f : size * 0.5f)); // text is drawn from whole points
}

int CodePanel::widthOf(std::string_view line, int tab) { return placeOf(line, static_cast<int>(line.size()), tab); }

CodePanel::CodePanel() : Panel("Code", "Code", icons::kFileCode) { open = false; }

// --- Files ---

bool CodePanel::canOpen(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || fs::file_size(file, ec) > kLargest || ec) return false;
    const auto text = readAll(file);
    return text && text->find('\0') == std::string::npos;
}

bool CodePanel::openFile(const fs::path& path, u32 line, u32 column) {
    const fs::path file = path.lexically_normal();
    auto it = std::ranges::find_if(m_files, [&](const auto& f) { return f->path == file; });
    if (it == m_files.end()) {
        if (!canOpen(file)) return false;
        auto f = std::make_unique<File>();
        f->path = file;
        f->name = file.filename().string();
        f->onDisk = readAll(file).value_or(std::string());
        std::error_code ec;
        f->written = fs::last_write_time(file, ec);
        f->text.open(f->onDisk, codeLanguageOf(f->name));
        f->colors.reset(f->text.language());
        f->text.takeChanged(); // all of it is new, and nothing in it moved
        m_files.push_back(std::move(f));
        it = m_files.end() - 1;
        for (const std::string& l : (*it)->text.lines()) (*it)->longest = std::max((*it)->longest, widthOf(l, (*it)->text.tabWidth()));
        changed(**it);
        (*it)->reveal = false;
    }
    show(static_cast<usize>(it - m_files.begin()));
    if (line > 0) {
        File& f = **it;
        f.text.setCursor({static_cast<int>(line) - 1, std::max(static_cast<int>(column) - 1, 0)});
        changed(f);
        f.center = true;
    }
    m_focusText = true;
    return true;
}

void CodePanel::show(usize i) {
    if (File* f = i != m_shown ? shown() : nullptr) f->scrollBack = true;
    m_shown = i;
    m_files[i]->scrollBack = true;
    m_revealTab = true;
    m_drag = Drag::None;
    m_mix = true;
    m_files[i]->asked = 0; // what the other files say may have changed
    closeHelp();
}

void CodePanel::close(usize i) {
    m_files.erase(m_files.begin() + static_cast<std::ptrdiff_t>(i));
    if (m_shown > i || (m_shown == m_files.size() && m_shown > 0)) --m_shown;
    if (File* f = shown()) f->scrollBack = true;
    m_foundOf = nullptr;
    m_mix = true;
    m_focusText = true;
    m_drag = Drag::None;
}

void CodePanel::askClose(usize i) {
    if (!m_files[i]->text.dirty()) return close(i);
    m_closing = i;
    m_askClose = true;
}

void CodePanel::closeAll() {
    m_files.clear();
    m_shown = 0;
    m_foundOf = nullptr;
    m_finding = false;
    m_reports.clear();
    m_search.open = false;
    m_search.stop = true;
    m_search.found = {};
}

std::vector<std::string> CodePanel::unsaved() const {
    std::vector<std::string> names;
    for (const auto& f : m_files)
        if (f->text.dirty()) names.push_back(f->name);
    return names;
}

bool CodePanel::save(EditorContext& ctx, File& f) {
    if (!f.text.dirty() && !f.gone) return true;
    if (!ctx.files.write) return false;
    std::string text = f.text.file();
    if (const std::string e = ctx.files.write(f.path, text, "Save " + f.name); !e.empty()) {
        log::error("Couldn't save {}: {}", f.name, e);
        return false;
    }
    f.text.setSaved();
    f.onDisk = std::move(text);
    f.conflict = f.gone = false;
    std::error_code ec;
    f.written = fs::last_write_time(f.path, ec);
    return true;
}

bool CodePanel::saveAll(EditorContext& ctx) {
    bool all = true;
    for (const auto& f : m_files)
        if (f->text.dirty()) all = save(ctx, *f) && all;
    return all;
}

std::vector<std::pair<fs::path, std::string>> CodePanel::changes() const {
    std::vector<std::pair<fs::path, std::string>> all;
    for (const auto& f : m_files)
        if (f->text.dirty()) all.emplace_back(f->path, f->text.file());
    return all;
}

void CodePanel::restore(const fs::path& file, const std::string& text) {
    if (!openFile(file)) { // it's gone since: its text is here still
        auto f = std::make_unique<File>();
        f->path = file;
        f->name = file.filename().string();
        f->gone = true;
        f->text.open({}, codeLanguageOf(f->name));
        f->colors.reset(f->text.language());
        m_files.push_back(std::move(f));
        show(m_files.size() - 1);
    }
    File& f = *m_files[m_shown];
    f.text.replaceAll(text);
    changed(f);
}

void CodePanel::moved(const fs::path& from, const fs::path& to) {
    for (const auto& f : m_files) {
        const fs::path rest = f->path.lexically_relative(from);
        if (rest.empty() || *rest.begin() == "..") continue;
        f->path = rest == "." ? to : (to / rest).lexically_normal();
        f->name = f->path.filename().string();
        f->gone = false;
        if (!f->languageChosen) setLanguage(*f, codeLanguageOf(f->name), false); // "notes.txt" became "notes.lua"
    }
}

// --- New scripts ---

void CodePanel::create(EditorContext& ctx, CodeLanguage language) {
    std::string name;
    for (const char c : std::string_view(m_newName))
        if (isWordByte(c) || c == '-' || (c == ' ' && !name.empty())) name += c;
    while (name.ends_with(' ')) name.pop_back();
    if (name.empty() || !ctx.project) name = language == CodeLanguage::Cpp ? "NewBehaviour" : "NewScript";
    m_newName[0] = '\0';
    fs::path file;
    if (language == CodeLanguage::Lua && ctx.createScriptAsset) {
        if (const std::string asset = ctx.createScriptAsset(name); !asset.empty()) file = ctx.assets->absolutePath(asset);
    } else if (language == CodeLanguage::CSharp && ctx.createCSharpScript) {
        if (const std::string made = ctx.createCSharpScript(name, {}); !made.empty()) file = ctx.assets->absolutePath("Scripts/" + made + ".cs");
    } else if (ctx.createCppBehaviour && ctx.project) {
        if (const std::string made = ctx.createCppBehaviour(name); !made.empty()) file = ctx.project->root / "Source" / (made + ".cpp");
    }
    if (file.empty() || !openFile(file)) return log::error("Couldn't create the script");
    if (ctx.showPanel) ctx.showPanel(id()); // a C++ one brings the FileSystem panel to the front
}

void CodePanel::drawNew(EditorContext& ctx) {
    if (!ui::beginPopup("##new", 200.0f)) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ImGui::InputTextWithHint("##name", "Name", m_newName, sizeof m_newName);
    ui::debugRect("code.new.name");
    ui::menuSeparator();
    const bool any = ctx.project != nullptr;
    if (ui::iconMenuItem(icons::kFileCode, "Lua Script", nullptr, false, any)) create(ctx, CodeLanguage::Lua);
    ui::debugRect("code.new.lua");
    if (ui::iconMenuItem(icons::kFileCode, "C# Script", nullptr, false, any)) create(ctx, CodeLanguage::CSharp);
    ui::debugRect("code.new.csharp");
    if (ui::iconMenuItem(icons::kFileCode, "C++ Behaviour", nullptr, false, any)) create(ctx, CodeLanguage::Cpp);
    ui::debugRect("code.new.cpp");
    ui::endPopup();
}

// A file changed by something else (undo in the editor, Git, another program, Assist) is read again. Changes made here are never lost:
// then the panel asks.
void CodePanel::followDisk() {
    const double now = ImGui::GetTime();
    if (now - m_checked < 0.4) return;
    m_checked = now;
    for (const auto& f : m_files) {
        std::error_code ec;
        const auto when = fs::last_write_time(f->path, ec);
        if (ec) { // removed, or moved
            f->gone = true;
            continue;
        }
        if (when == f->written && !f->gone) continue;
        const std::optional<std::string> text = readAll(f->path);
        if (!text) continue;
        f->gone = false;
        f->written = when;
        if (*text == f->onDisk) continue;
        f->onDisk = *text;
        if (f->text.dirty() && f->text.file() != *text) {
            f->conflict = true;
            continue;
        }
        f->text.replaceAll(*text);
        f->text.setSaved();
        changed(*f);
        f->reveal = false;
    }
}

// --- After a change ---

void CodePanel::rebuildRows(File& f) {
    f.rows.clear();
    std::erase_if(f.folded, [&](int line) { return f.text.foldEnd(line) == line; });
    if (f.folded.empty()) return;
    for (int i = 0; i < static_cast<int>(f.text.lines().size()); ++i) {
        f.rows.push_back(i);
        if (f.folded.contains(i)) i = f.text.foldEnd(i);
    }
}

void CodePanel::unfold(File& f, int line) {
    const usize was = f.folded.size();
    std::erase_if(f.folded, [&](int top) { return top < line && f.text.foldEnd(top) >= line; });
    if (f.folded.size() != was) rebuildRows(f);
}

void CodePanel::changed(File& f) {
    if (const auto from = f.text.takeChanged()) {
        f.colors.changed(*from);
        const int lines = static_cast<int>(f.text.lines().size());
        followReports(f, *from, lines - f.lineCount);
        searchAgain(0.4);
        f.longest = 0;
        for (const std::string& line : f.text.lines()) f.longest = std::max(f.longest, widthOf(line, f.text.tabWidth()));
        // Lines below may have moved, so what's folded there may not be a block any more.
        std::erase_if(f.folded, [&](int line) { return line >= *from; });
        rebuildRows(f);
    }
    f.lineCount = static_cast<int>(f.text.lines().size());
    for (const CodeCursor& c : f.text.cursors()) unfold(f, c.head.line);
    f.reveal = true;
    m_typed = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
}

// --- Keys ---

bool CodePanel::keys(EditorContext& ctx, File& f, int page, std::string& typed) {
    CodeBuffer& t = f.text;
    ImGuiIO& io = ImGui::GetIO();
    const bool mac = io.ConfigMacOSXBehaviors, shift = io.KeyShift;
    const ImGuiKeyChord mod = ImGuiMod_Ctrl; // Cmd on macOS: Dear ImGui trades them
    const ImGuiKeyChord word = mac ? ImGuiMod_Alt : ImGuiMod_Ctrl;
    const ImGuiKeyChord s = shift ? ImGuiMod_Shift : 0;
    bool did = true;

    if (pressed(mod | ImGuiKey_Z)) t.undo();
    else if (pressed(mod | ImGuiMod_Shift | ImGuiKey_Z) || (!mac && pressed(mod | ImGuiKey_Y))) t.redo();
    else if (pressed(mod | ImGuiKey_A)) t.selectAll();
    else if (pressed(mod | ImGuiKey_C)) ImGui::SetClipboardText(t.copy().c_str());
    else if (pressed(mod | ImGuiKey_X)) ImGui::SetClipboardText(t.cut().c_str());
    else if (pressed(mod | ImGuiKey_V)) {
        if (const char* clip = ImGui::GetClipboardText()) t.paste(clip);
    } else if (pressed(mod | ImGuiKey_D)) t.selectNext();
    else if (pressed(mod | ImGuiKey_L)) t.selectLine(t.main().head.line);
    else if (pressed(mod | ImGuiKey_Slash)) t.toggleComment();
    else if (pressed(mod | ImGuiMod_Shift | ImGuiKey_K)) t.deleteLines();
    else if (pressed(mod | ImGuiMod_Alt | ImGuiKey_UpArrow)) t.addCursorBeside(-1);
    else if (pressed(mod | ImGuiMod_Alt | ImGuiKey_DownArrow)) t.addCursorBeside(1);
    else if (pressed(ImGuiMod_Alt | ImGuiKey_UpArrow)) t.moveLines(true);
    else if (pressed(ImGuiMod_Alt | ImGuiKey_DownArrow)) t.moveLines(false);
    else if (pressed(ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_DownArrow)) t.copyLines();
    else if (pressed(s | ImGuiKey_LeftArrow)) t.move(Step::Letter, true, shift);
    else if (pressed(s | ImGuiKey_RightArrow)) t.move(Step::Letter, false, shift);
    else if (pressed(s | ImGuiKey_UpArrow)) t.move(Step::Line, true, shift);
    else if (pressed(s | ImGuiKey_DownArrow)) t.move(Step::Line, false, shift);
    else if (pressed(s | word | ImGuiKey_LeftArrow)) t.move(Step::Word, true, shift);
    else if (pressed(s | word | ImGuiKey_RightArrow)) t.move(Step::Word, false, shift);
    else if (pressed(s | ImGuiKey_PageUp)) t.move(Step::Page, true, shift, page);
    else if (pressed(s | ImGuiKey_PageDown)) t.move(Step::Page, false, shift, page);
    else if (pressed(s | ImGuiKey_Home) || (mac && pressed(s | mod | ImGuiKey_LeftArrow))) t.home(shift);
    else if (pressed(s | ImGuiKey_End) || (mac && pressed(s | mod | ImGuiKey_RightArrow))) t.lineEnd(shift);
    else if (pressed(s | mod | ImGuiKey_Home) || (mac && pressed(s | mod | ImGuiKey_UpArrow))) t.move(Step::File, true, shift);
    else if (pressed(s | mod | ImGuiKey_End) || (mac && pressed(s | mod | ImGuiKey_DownArrow))) t.move(Step::File, false, shift);
    else if (pressed(word | ImGuiKey_Backspace)) t.erase(Step::Word, true);
    else if (pressed(word | ImGuiKey_Delete)) t.erase(Step::Word, false);
    else if (mac && pressed(mod | ImGuiKey_Backspace)) t.erase(Step::Line, true);
    else if (pressed(s | ImGuiKey_Backspace)) t.erase(Step::Letter, true);
    else if (pressed(ImGuiKey_Delete)) t.erase(Step::Letter, false);
    else if (pressed(s | ImGuiKey_Enter) || pressed(s | ImGuiKey_KeypadEnter)) t.newLine();
    else if (pressed(ImGuiKey_Tab)) t.tab(false);
    else if (pressed(ImGuiMod_Shift | ImGuiKey_Tab)) t.tab(true);
    else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (t.cursors().size() == 1 && !t.main().selects()) m_finding = false;
        t.oneCursor();
    } else {
        did = false;
    }
    if (pressed(mod | ImGuiKey_F)) openFind(f, false);
    if (pressed(mod | ImGuiMod_Alt | ImGuiKey_F) || (!mac && pressed(mod | ImGuiKey_H))) openFind(f, true);
    if (mac ? pressed(mod | ImGuiKey_G) : pressed(ImGuiKey_F3)) find(f, false);
    if (pressed(mac ? ImGuiMod_Super | ImGuiKey_G : mod | ImGuiKey_G)) openPick(f, Pick::Line);
    if (pressed(mod | ImGuiKey_W)) askClose(m_shown);
    if (pressed(mod | ImGuiKey_Equal) || pressed(mod | ImGuiMod_Shift | ImGuiKey_Equal) || pressed(mod | ImGuiKey_KeypadAdd)) setTextSize(ctx, ctx.codeLook.size + 1.0f); // "+" is on "="
    if (pressed(mod | ImGuiKey_Minus) || pressed(mod | ImGuiKey_KeypadSubtract)) setTextSize(ctx, ctx.codeLook.size - 1.0f);
    if (pressed(mod | ImGuiKey_0) || pressed(mod | ImGuiKey_Keypad0)) setTextSize(ctx, CodeLook::kUsual);

    // Letters. With Ctrl or Cmd they're commands; Alt Gr, which is both Ctrl and Alt, writes.
    const bool command = (io.KeyCtrl && !io.KeyAlt) || io.KeySuper;
    if (!command)
        for (const ImWchar c : io.InputQueueCharacters)
            if (c >= 32 && c != 127 && !(c >= 0xE000 && c <= 0xF8FF)) { // not what macOS sends for the arrows
                char utf8[5] = {};
                ImTextCharToUtf8(utf8, c);
                typed += utf8;
            }
    io.InputQueueCharacters.resize(0);
    if (!typed.empty()) {
        // Letter by letter, as brackets close; other languages' letters whole.
        for (usize i = 0; i < typed.size();) {
            usize n = 1;
            while (i + n < typed.size() && (static_cast<unsigned char>(typed[i + n]) & 0xC0) == 0x80) ++n;
            t.type(std::string_view(typed).substr(i, n));
            i += n;
        }
        did = true;
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Space) || (mac && pressed(ImGuiMod_Super | ImGuiKey_Space))) { // what could come next, asked for
        openOffers(ctx, f, true);
        ask(f, CodeQuestion::Ask::Call, t.main().head);
        io.InputQueueCharacters.resize(0);
    }
    if (pressed(ImGuiKey_F12)) ask(f, CodeQuestion::Ask::Place, t.main().head);
    if (pressed(ImGuiKey_F8)) nextProblem(f);
    if (did) changed(f);
    return did;
}

// --- Drawing ---

void CodePanel::drawText(EditorContext& ctx, File& f, ImVec2 size) {
    const CodePalette& c = codeColors();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.background.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    if (m_focusText) ImGui::SetNextWindowFocus();
    m_focusText = false;
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, 0);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, c.muted.withAlpha(0.35f).vec4());
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, c.muted.withAlpha(0.55f).vec4());
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, c.muted.withAlpha(0.75f).vec4());
    ImGui::BeginChild("##text", size, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);

    ImFont* font = fonts().code;
    const float fs = ctx.codeLook.size;
    const float letter = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, "0").x;
    const float row = ctx.codeLook.row();
    CodeBuffer& t = f.text;
    const int tab = t.tabWidth();
    const auto rowCount = [&] { return static_cast<int>(f.rows.empty() ? t.lines().size() : f.rows.size()); };
    const auto lineAt = [&](int r) { return f.rows.empty() ? r : f.rows[at(r)]; };
    const auto rowOf = [&](int line) {
        if (f.rows.empty()) return line;
        return static_cast<int>(std::ranges::upper_bound(f.rows, line) - f.rows.begin()) - 1;
    };
    if (ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.0f) { // Cmd on macOS. A trackpad's come in parts
        m_turned += ImGui::GetIO().MouseWheel;
        if (std::abs(m_turned) >= 1.0f) setTextSize(ctx, ctx.codeLook.size + std::trunc(m_turned));
        m_turned -= std::trunc(m_turned);
    }
    const float digits = static_cast<float>(std::max<usize>(std::to_string(t.lines().size()).size(), 3));
    const float gutter = std::round(kPad + digits * letter + kFoldWidth + 4.0f);

    const ImVec2 view = ImGui::GetWindowSize();
    if (f.row > 0.0f && row != f.row) { // letters of another size: the line at the top stays there
        f.scroll = {f.scroll.x * row / f.row, f.scroll.y * row / f.row};
        f.scrollBack = true;
    }
    f.row = row;
    if (f.scrollBack) {
        ImGui::SetScrollX(f.scroll.x);
        ImGui::SetScrollY(f.scroll.y);
    }
    // Room above the text for the box that finds, so that it covers no line; what's in view stays where it is.
    const float pad = 4.0f + findHeight();
    if (f.pad > 0.0f && pad != f.pad && ImGui::GetScrollY() > 0.0f && !f.scrollBack) ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() + pad - f.pad));
    f.pad = pad;
    const bool focused = ImGui::IsWindowFocused();
    const int page = std::max(1, static_cast<int>(view.y / row) - 2);
    if (focused && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        g.WantTextInputNextFrame = 1; // typing is for here, not for the editor's one-key commands or the game
        ctx.panelCommands.save = [this, &ctx] {
            if (File* s = shown()) save(ctx, *s);
        };
        const u64 before = t.state();
        std::string typed;
        const bool took = offerKeys(f);
        const bool did = !took && keys(ctx, f, page, typed);
        if (f.readOnly)
            while (t.state() != before && t.undo()) {}
        if (shown() != &f) { // it was closed
            ImGui::EndChild();
            return;
        }
        if (before != t.state()) m_foundOf = nullptr;
        if (did) typedForHelp(ctx, f, before == t.state() ? std::string() : typed, before == t.state());
    } else if (!m_offersFocused) {
        closeHelp();
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos(); // of the text, scrolled
    const float left = ImGui::GetWindowPos().x;        // of the gutter, which doesn't scroll sideways
    const float textX = origin.x + gutter;
    const auto xOf = [&](CodePos p) { return textX + static_cast<float>(placeOf(t.lines()[at(p.line)], p.column, tab)) * letter; };
    const auto yOf = [&](int line) { return origin.y + pad + static_cast<float>(rowOf(line)) * row; };

    // The whole text's room, so that it scrolls; and past its end, so that the last line can be read without looking down.
    ImGui::SetNextItemAllowOverlap(); // for the buttons behind a line with a mistake
    ImGui::InvisibleButton("##room", {std::max(gutter + static_cast<float>(f.longest + 4) * letter, view.x - ImGui::GetStyle().ScrollbarSize), std::max(pad + static_cast<float>(rowCount()) * row + view.y * 0.5f, view.y - ImGui::GetStyle().ScrollbarSize)});
    const bool hovered = ImGui::IsItemHovered(), activated = ImGui::IsItemActivated();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overGutter = mouse.x < left + gutter;
    // Kept in range before it's a whole number: without a mouse, its place is -FLT_MAX.
    const auto rowAt = [&](float y) { return static_cast<int>(std::clamp((y - origin.y - pad) / row, 0.0f, static_cast<float>(rowCount() - 1))); };
    const int mouseRow = rowAt(mouse.y);
    const auto posAt = [&](ImVec2 p) {
        const int r = rowAt(p.y);
        return CodePos{lineAt(r), columnAt(t.lines()[at(lineAt(r))], (p.x - textX) / letter, tab)};
    };
    if (hovered && !overGutter) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (activated) {
        const ImGuiIO& io = ImGui::GetIO();
        const CodePos p = posAt(mouse);
        if (overGutter && mouse.x > left + gutter - kFoldWidth - 4.0f && t.foldEnd(lineAt(mouseRow)) > lineAt(mouseRow)) {
            const int line = lineAt(mouseRow);
            if (!f.folded.erase(line)) {
                f.folded.insert(line);
                // A cursor inside comes out to the line that stays.
                const CodeCursor k = t.main();
                if (k.head.line > line && k.head.line <= t.foldEnd(line)) t.setCursor({line, static_cast<int>(t.lines()[at(line)].size())});
            }
            rebuildRows(f);
        } else {
            const int clicks = io.MouseClickedCount[0];
            if (overGutter || clicks == 3) {
                t.selectLine(p.line);
                m_drag = Drag::Lines;
            } else if (clicks == 2) {
                t.selectWord(p);
                m_drag = Drag::Words;
            } else if (io.KeyCtrl) { // Cmd on macOS
                t.setCursor(p);
                ask(f, CodeQuestion::Ask::Place, p);
                m_drag = Drag::None;
            } else if (io.KeyAlt) {
                t.addCursor(p);
                m_drag = Drag::None;
            } else {
                t.setCursor(p, io.KeyShift);
                m_drag = Drag::Letters;
            }
            m_dragFrom = t.main().range();
            if (m_drag == Drag::Letters) m_dragFrom = {t.main().anchor, t.main().anchor};
            changed(f);
            f.reveal = false;
            closeHelp();
        }
    }
    if (!ImGui::IsItemActive()) m_drag = Drag::None;
    if (m_drag != Drag::None && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
        const CodePos p = posAt(mouse);
        CodeRange to{p, p};
        CodeBuffer probe; // how far a word or a line reaches
        if (m_drag == Drag::Lines) to = {{p.line, 0}, p.line + 1 < static_cast<int>(t.lines().size()) ? CodePos{p.line + 1, 0} : t.end()};
        if (m_drag == Drag::Words) {
            probe.open(t.lines()[at(p.line)], CodeLanguage::Plain);
            probe.selectWord({0, p.column});
            to = {{p.line, probe.main().range().from.column}, {p.line, probe.main().range().to.column}};
        }
        const bool back = to.from < m_dragFrom.from;
        t.setCursor(back ? m_dragFrom.to : m_dragFrom.from);
        t.setCursor(back ? to.from : std::max(to.to, m_dragFrom.to), true);
        if (m_drag == Drag::Letters) {
            t.setCursor(m_dragFrom.from);
            t.setCursor(p, true);
        }
        m_typed = ImGui::GetTime();
        // Held outside, the text goes on that way.
        const float top = ImGui::GetWindowPos().y, over = mouse.y < top ? mouse.y - top : mouse.y > top + view.y ? mouse.y - top - view.y : 0.0f;
        if (over != 0.0f) ImGui::SetScrollY(ImGui::GetScrollY() + over * 0.4f);
        const float aside = mouse.x < left + gutter ? mouse.x - left - gutter : mouse.x > left + view.x ? mouse.x - left - view.x : 0.0f;
        if (aside != 0.0f) ImGui::SetScrollX(ImGui::GetScrollX() + aside * 0.4f);
    }

    // The cursor comes into view after it moved.
    if ((f.reveal || f.center) && !f.scrollBack) {
        const CodePos p = t.main().head;
        const float y = pad + static_cast<float>(rowOf(p.line)) * row, x = static_cast<float>(placeOf(t.lines()[at(p.line)], p.column, tab)) * letter;
        const float sy = ImGui::GetScrollY(), sx = ImGui::GetScrollX();
        const float high = view.y - ImGui::GetStyle().ScrollbarSize, wide = view.x - gutter - ImGui::GetStyle().ScrollbarSize;
        const bool out = y < sy + pad || y + row * 2.0f > sy + high;
        if (f.center && out) ImGui::SetScrollY(std::max(0.0f, y - high * 0.4f));
        else if (y < sy + pad) ImGui::SetScrollY(std::max(0.0f, y - pad));
        else if (y + row * 2.0f > sy + high) ImGui::SetScrollY(y + row * 2.0f - high);
        if (x < sx) ImGui::SetScrollX(std::max(0.0f, x - letter * 4.0f));
        else if (x + letter * 4.0f > sx + wide) ImGui::SetScrollX(x + letter * 4.0f - wide);
        f.reveal = f.center = false;
    }
    f.scroll = f.scrollBack ? f.scroll : ImVec2{ImGui::GetScrollX(), ImGui::GetScrollY()};
    f.scrollBack = false;
    f.scrollMost = ImGui::GetScrollMaxY();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float top = ImGui::GetWindowPos().y, bottom = top + view.y;
    const int first = std::clamp(static_cast<int>((top - origin.y - pad) / row) - 1, 0, rowCount() - 1);
    const int last = std::clamp(static_cast<int>((bottom - origin.y - pad) / row) + 1, 0, rowCount() - 1);
    const bool alone = t.cursors().size() == 1;
    const auto box = [&](CodeRange r, ImU32 fill, ImU32 edge) { // over the text of a range, on the lines that are shown
        for (int i = std::max(r.from.line, lineAt(first)); i <= std::min(r.to.line, lineAt(last)); ++i) {
            if (!f.rows.empty() && !std::ranges::binary_search(f.rows, i)) continue;
            const float x0 = i == r.from.line ? xOf(r.from) : textX;
            const float x1 = i == r.to.line ? xOf(r.to) : xOf({i, static_cast<int>(t.lines()[at(i)].size())}) + letter * 0.6f; // the line's end is selected too
            if (fill) dl->AddRectFilled({x0, yOf(i)}, {x1, yOf(i) + row}, fill);
            if (edge) dl->AddRect({x0, yOf(i)}, {x1, yOf(i) + row}, edge, 2.0f);
        }
    };
    dl->PushClipRect({left + gutter - 2.0f, top}, {left + view.x, bottom}, true);
    if (alone && focused && !t.main().selects()) dl->AddRectFilled({left + gutter, yOf(t.main().head.line)}, {left + view.x, yOf(t.main().head.line) + row}, c.line.u32());
    if (m_finding && m_foundOf == &f)
        for (const CodeRange& r : m_found)
            if (r.to.line >= lineAt(first) && r.from.line <= lineAt(last)) box(r, c.found.u32(), 0);
    for (const CodeCursor& k : t.cursors())
        if (k.selects()) box(k.range(), c.selection.u32(), 0);
    if (focused)
        if (const auto pair = t.brackets())
            for (const CodePos p : {pair->first, pair->second}) box({p, {p.line, p.column + 1}}, 0, c.bracket.u32());

    for (int r = first; r <= last; ++r) {
        const int i = lineAt(r);
        const std::string& line = t.lines()[at(i)];
        const float y = origin.y + pad + static_cast<float>(r) * row, ty = std::round(y + (row - fs) * 0.5f);
        // Lines down the blocks, where only spaces are.
        const int in = t.indentOf(i);
        for (int step = tab; step < in; step += tab) {
            const float x = std::round(textX + static_cast<float>(step) * letter);
            dl->AddLine({x, y}, {x, y + row}, c.indent.u32());
        }
        // The text, a run of one color at a time. Only what's in view: a line can be very long.
        int place = 0;
        const auto run = [&](int from, int to, ImU32 color) {
            int start = from;
            const auto flush = [&](int until, int where) {
                const float x = textX + static_cast<float>(where) * letter;
                if (until > start && x < left + view.x && x + static_cast<float>(until - start) * letter > left) dl->AddText(font, fs, {x, ty}, color, line.data() + start, line.data() + until);
                start = until;
            };
            int where = place;
            for (int k = from; k < to;) {
                const auto u = static_cast<unsigned char>(line[at(k)]);
                if (u == '\t') {
                    flush(k, where);
                    place += tab - place % tab;
                    start = ++k;
                    where = place;
                } else if (u >= 0x80) { // on its own place, however wide its font makes it
                    flush(k, where);
                    int end = k + 1;
                    while (end < to && (static_cast<unsigned char>(line[at(end)]) & 0xC0) == 0x80) ++end;
                    flush(end, place);
                    ++place;
                    k = end;
                    where = place;
                } else {
                    ++place;
                    ++k;
                }
            }
            flush(to, where);
        };
        int done = 0;
        for (const CodeSpan& span : f.colors.of(t.lines(), i)) {
            run(done, span.from, c.text.u32());
            run(span.from, span.to, tokenColor(span.token).u32());
            done = span.to;
        }
        run(done, static_cast<int>(line.size()), c.text.u32());
        if (f.folded.contains(i)) {
            const float x = textX + static_cast<float>(place + 1) * letter;
            dl->AddRect({x, y + 3.0f}, {x + letter * 3.0f, y + row - 3.0f}, c.muted.u32(), 2.0f);
            dl->AddText(font, fs, {x + letter * 0.5f, ty - fs * 0.2f}, c.muted.u32(), "..");
        }
    }
    // A wave under what's wrong.
    for (const CodeProblem& p : f.problems) {
        const CodePos from = t.clamp(p.range.from), to = t.clamp(p.range.to);
        if (from.line > lineAt(last) || from.line < lineAt(first) || (!f.rows.empty() && !std::ranges::binary_search(f.rows, from.line))) continue;
        const float x0 = xOf(from), y = yOf(from.line) + row - 3.0f;
        const float x1 = std::max(to.line == from.line ? xOf(to) : xOf({from.line, static_cast<int>(t.lines()[at(from.line)].size())}), x0 + letter);
        std::vector<ImVec2> wave;
        for (float x = std::max(x0, left - 8.0f); x <= std::min(x1, left + view.x + 8.0f); x += 2.5f) wave.push_back({x, y + (wave.size() % 2 ? 1.5f : -1.0f)});
        if (wave.size() > 1) dl->AddPolyline(wave.data(), static_cast<int>(wave.size()), (p.error ? c.error : c.warning).u32(), 1.0f);
    }
    // Reduce motion keeps it still.
    const CodeCursorLook seen = codeCursorAt(ImGui::GetIO().ConfigInputTextCursorBlink ? ctx.codeLook.motion : CodeCursorMotion::Solid, ImGui::GetTime() - m_typed);
    if (focused && seen.alpha > 0.0f && seen.high > 0.0f)
        for (const CodeCursor& k : t.cursors()) {
            using enum CodeCursorStyle;
            const std::string& line = t.lines()[at(k.head.line)];
            const CodeCursorStyle style = ctx.codeLook.cursor;
            const bool under = style == Underline || style == UnderlineThin, whole = style == Block || style == BlockOutline;
            const float x = std::round(xOf(k.head)), y = yOf(k.head.line), wide = std::max(std::round(letter), 2.0f), half = (row - 2.0f) * 0.5f * seen.high;
            ImVec2 min{x, y + 1.0f + (row - 2.0f) * 0.5f - half}, max{x + (whole || under ? wide : style == LineThin ? 1.0f : 2.0f), y + row - 1.0f - ((row - 2.0f) * 0.5f - half)};
            if (under) min.y = max.y - (style == Underline ? 2.0f : 1.0f);
            const ImU32 color = c.cursor.withAlpha(seen.alpha).u32();
            if (style == BlockOutline) dl->AddRect(min, max, color);
            else dl->AddRectFilled(min, max, color);
            if (style == Block && at(k.head.column) < line.size() && line[at(k.head.column)] != '\t') { // its letter, cut out of it
                usize end = at(k.head.column) + 1;
                while (end < line.size() && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) ++end;
                dl->PushClipRect(min, max, true);
                dl->AddText(font, fs, {xOf(k.head), std::round(y + (row - fs) * 0.5f)}, c.background.withAlpha(seen.alpha).u32(), line.data() + k.head.column, line.data() + end);
                dl->PopClipRect();
            }
        }
    dl->PopClipRect();

    // The numbers, over what's scrolled under them.
    const auto wrong = [&](int line) {
        int most = 0;
        for (const CodeProblem& p : f.problems)
            if (p.range.from.line == line) most = std::max(most, p.error ? 2 : 1);
        return most;
    };
    dl->AddRectFilled({left, top}, {left + gutter - 2.0f, bottom}, c.background.u32());
    for (int r = first; r <= last; ++r) {
        const int i = lineAt(r);
        const float y = origin.y + pad + static_cast<float>(r) * row;
        const std::string number = std::to_string(i + 1);
        const bool here = i == t.main().head.line;
        dl->AddText(font, fs, {left + kPad + (digits - static_cast<float>(number.size())) * letter, std::round(y + (row - fs) * 0.5f)}, (wrong(i) == 2 ? c.error : wrong(i) == 1 ? c.warning : here ? c.lineNumberHere : c.lineNumber).u32(), number.c_str());
        const bool closed = f.folded.contains(i);
        if (closed || (hovered && overGutter && t.foldEnd(i) > i)) ui::drawIcon(dl, closed ? icons::kChevronRight : icons::kChevronDown, {left + gutter - kFoldWidth * 0.5f - 4.0f, y + row * 0.5f}, 11.0f, c.muted.u32());
    }

    // Where the system shows what's being composed, for languages written that way.
    if (focused) {
        ImGuiPlatformImeData& ime = ImGui::GetCurrentContext()->PlatformImeData;
        ime.WantVisible = ime.WantTextInput = true;
        ime.InputPos = {xOf(t.main().head), yOf(t.main().head.line)};
        ime.InputLineHeight = row;
        ime.ViewportId = ImGui::GetWindowViewport()->ID;
    }
    ui::debugRect("code.text", {left + gutter, top}, {left + view.x, bottom});
    ui::debugRect("code.line-1", {textX, origin.y + pad}, {textX + letter * 10.0f, origin.y + pad + row});

    const CodePos under = posAt(mouse);
    drawTextMenu(ctx, f, under);
    if (const int here = t.main().head.line; problemOn(f, here) && (f.rows.empty() || std::ranges::binary_search(f.rows, here)) && yOf(here) >= top && yOf(here) + row <= bottom)
        drawAskButtons(ctx, f, {std::max(xOf({here, static_cast<int>(t.lines()[at(here)].size())}) + letter * 3.0f, left + gutter), yOf(here)}, row);
    drawHover(f, under, hovered && !overGutter && m_drag == Drag::None && mouse.x < xOf({under.line, static_cast<int>(t.lines()[at(under.line)].size())}) && mouse.y < origin.y + pad + static_cast<float>(rowCount()) * row);
    const CodePos head = t.main().head;
    const float headY = yOf(head.line);
    if (headY >= top - row && headY < bottom) {
        drawCall({xOf(t.clamp({head.line, std::min(m_call.at.column, head.column)})), headY}, row);
        drawOffers(f, {xOf(t.clamp(m_offers.from)), headY}, row);
    }
    ImGui::EndChild();
}

namespace {

// A tab that's one with what's under it: round at the top, and curving out to both sides at its foot.
void openTab(ImDrawList* dl, ImVec2 min, ImVec2 max, float radius, ImU32 color) {
    dl->PathArcTo({min.x - radius, max.y - radius}, radius, IM_PI * 0.5f, 0.0f);
    dl->PathArcTo({min.x + radius, min.y + radius}, radius, IM_PI, IM_PI * 1.5f);
    dl->PathArcTo({max.x - radius, min.y + radius}, radius, -IM_PI * 0.5f, 0.0f);
    dl->PathArcTo({max.x + radius, max.y - radius}, radius, IM_PI, IM_PI * 0.5f);
    dl->PathFillConcave(color);
}

} // namespace

// The strip of open files, right on top of the text: the shown one's tab stands on it, the others lie back (D-433).
void CodePanel::drawTabs(EditorContext& ctx) {
    const CodePalette& c = codeColors();
    const ThemeMetrics& m = metrics();
    const float high = m.codeTabs, radius = m.radiusCodeTab, buttons = m.iconButton * 4.0f + 14.0f;
    const ImVec2 strip = ImGui::GetCursorScreenPos();
    const float all = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddRectFilled(strip, {strip.x + all, strip.y + high}, c.tabStrip.u32(), m.radiusInput, ImDrawFlags_RoundTop);
    ui::debugRect("code.tabs", strip, {strip.x + all, strip.y + high});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, 0);
    ImGui::BeginChild("##files", {all - buttons, high}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0f) ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * 60.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    usize toShow = SIZE_MAX, toClose = SIZE_MAX;
    ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x + radius, ImGui::GetCursorScreenPos().y}); // room for the first one's foot
    bool lineBefore = false; // a line goes between two that lie back
    for (usize i = 0; i < m_files.size(); ++i) {
        const File& f = *m_files[i];
        ImGui::PushID(f.path.string().c_str());
        constexpr float kSide = 12.0f, kClose = 26.0f;
        const float wide = std::round(kSide + ui::textSize(fonts().medium, m.fontTab, f.name).x + kClose);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool on = i == m_shown;
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##tab", {wide, high})) toShow = i;
        const bool over = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
        ui::debugRect("code.tab." + f.name);
        if (over && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) toClose = i;
        if (over) {
            const ui::PathFont font;
            ImGui::SetItemTooltip("%s", f.path.string().c_str());
        }
        if (on && m_revealTab) ImGui::SetScrollHereX(0.5f);
        const float cy = p.y + (high + kTabTop) * 0.5f;
        if (on) openTab(dl, {p.x, p.y + kTabTop}, {p.x + wide, p.y + high}, radius, c.tabActive.u32());
        else if (over) dl->AddRectFilled({p.x + 2.0f, p.y + kTabTop}, {p.x + wide - 2.0f, p.y + high - 3.0f}, c.tabHover.u32(), radius);
        if (lineBefore && !on && !over) dl->AddLine({p.x, cy - 7.0f}, {p.x, cy + 7.0f}, c.tabLine.u32());
        lineBefore = !on && !over;
        const Color text = on ? c.tabActiveText : f.gone ? c.warning : over ? c.text : c.tabText;
        ui::drawText(dl, fonts().medium, m.fontTab, {p.x + kSide, textTop(fonts().medium, m.fontTab, cy)}, text.u32(), f.name);
        // A dot while there's something to save, and what closes it under the mouse.
        const ImVec2 x{p.x + wide - 13.0f, cy};
        ImGui::SetCursorScreenPos({x.x - 8.0f, x.y - 8.0f});
        if (ImGui::InvisibleButton("##close", {16.0f, 16.0f})) toClose = i;
        ui::debugRect("code.close." + f.name);
        const bool overX = ImGui::IsItemHovered();
        if (overX) dl->AddRectFilled({x.x - 8.0f, x.y - 8.0f}, {x.x + 8.0f, x.y + 8.0f}, text.withAlpha(0.18f).u32(), m.radiusSmall);
        if (f.text.dirty() && !overX) dl->AddCircleFilled(x, 3.5f, text.u32());
        else if (on || over || overX) { // drawn, to be in the middle exactly
            const ImU32 color = text.withAlpha(overX ? 1.0f : 0.8f).u32();
            constexpr float kArm = 3.5f;
            dl->AddLine({x.x - kArm, x.y - kArm}, {x.x + kArm, x.y + kArm}, color, 1.2f);
            dl->AddLine({x.x - kArm, x.y + kArm}, {x.x + kArm, x.y - kArm}, color, 1.2f);
        }
        ImGui::SetCursorScreenPos({p.x + wide, p.y});
        ImGui::PopID();
    }
    ImGui::Dummy({radius + 1.0f, 1.0f});
    m_revealTab = false;
    ImGui::EndChild();

    // What the panel does, in the strip's own colors.
    ImDrawList* on = ImGui::GetWindowDrawList();
    float x = strip.x + all - buttons + 8.0f;
    const auto button = [&](const char* id, const char* icon, const char* about, const char* name, bool active = false) {
        const ImVec2 p{x, strip.y + std::round((high - m.iconButton) * 0.5f)}, q{p.x + m.iconButton, p.y + m.iconButton};
        x += m.iconButton + 1.0f;
        ImGui::SetCursorScreenPos(p);
        const bool click = ImGui::InvisibleButton(id, {m.iconButton, m.iconButton}), over = ImGui::IsItemHovered();
        ui::debugRect(name);
        if (over || active) on->AddRectFilled(p, q, c.tabHover.u32(), m.radiusButton);
        ui::drawIcon(on, icon, {(p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f}, m.iconSize, (over || active ? c.text : c.tabText).u32());
        if (over && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", about);
        return click;
    };
    File* f = shown();
    if (button("##plus", icons::kPlus, "New script", "code.new")) ui::openMenu("##new");
    if (button("##save", icons::kSave, "Save", "code.save") && f) save(ctx, *f);
    if (button("##search", icons::kSearch, "Find and replace", "code.search", m_finding) && f) {
        if (m_finding) m_finding = false;
        else openFind(*f, false);
    }
    if (button("##searchAll", icons::kTextSearch, "Find in all scripts", "code.search-all", m_search.open)) {
        if (m_search.open) m_search.open = false;
        else openSearch();
    }
    ImGui::SetCursorScreenPos({strip.x, strip.y + high}); // with nothing between it and the text
    if (toShow != SIZE_MAX && toShow != m_shown) show(toShow);
    if (toShow != SIZE_MAX) m_focusText = true;
    if (toClose != SIZE_MAX) askClose(toClose);
}

void CodePanel::drawConflict(EditorContext& ctx, File& f) {
    const ThemeMetrics& m = metrics();
    wrapped(f.name + " was changed outside this panel, and has changes here that aren't saved.", colors().statusWarning);
    if (ui::secondaryButton("##mine", nullptr, "Keep Mine", {92.0f, m.inputHeight})) save(ctx, f);
    ui::debugRect("code.keep-mine");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::secondaryButton("##theirs", nullptr, "Use the File", {100.0f, m.inputHeight})) { // which can be undone, here
        f.text.replaceAll(f.onDisk);
        f.text.setSaved();
        f.conflict = false;
        changed(f);
    }
    ui::debugRect("code.use-file");
}

void CodePanel::drawCloseDialog(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    if (m_askClose) ImGui::OpenPopup("Unsaved File");
    m_askClose = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({400.0f, 0.0f});
    if (ui::beginDialog("Unsaved File", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings, false)) {
        const bool there = m_closing < m_files.size();
        if (there) ImGui::TextWrapped("Save changes to %s before closing it?", m_files[m_closing]->name.c_str());
        ImGui::Dummy({0.0f, 8.0f});
        bool done = !there;
        if (ui::secondaryButton("##dontsave", nullptr, "Don't Save", {100.0f, m.inputHeight}) && there) {
            close(m_closing);
            done = true;
        }
        ui::debugRect("code.dont-save");
        ImGui::SameLine();
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) done = true;
        ImGui::SameLine();
        if (!done && ui::primaryButton("##save", nullptr, "Save", {80.0f, m.inputHeight}) && there) {
            if (save(ctx, *m_files[m_closing])) close(m_closing);
            done = true;
        }
        if (done) {
            m_closing = SIZE_MAX;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void CodePanel::draw(EditorContext& ctx) {
    followDisk();
    takeReports();
    if (!ctx.project) m_search.open = false;
    const float all = searchHeight(ImGui::GetContentRegionAvail().y);
    if (m_files.empty()) {
        if (!ctx.project) {
            ui::emptyState(icons::kFileCode, "No file is open", "Open a project to write its scripts here.");
            return;
        }
        const ImVec2 corner = ImGui::GetCursorScreenPos(), whole = ImGui::GetContentRegionAvail();
        if (all > 0.0f) ImGui::BeginChild("##none", {0.0f, whole.y - all - 4.0f});
        const int made = ui::emptyState(icons::kFileCode, "No file is open", "Double-click a script in Assets or FileSystem to write in it here, or make one.",
                                        {{"##lua", icons::kPlus, "Lua Script"}, {"##csharp", icons::kPlus, "C# Script"}, {"##cpp", icons::kPlus, "C++ Behaviour"}});
        if (all > 0.0f) {
            ImGui::EndChild();
            ImGui::SetCursorScreenPos({corner.x, corner.y + whole.y - all});
            drawSearch(ctx, all);
        }
        if (made >= 0) create(ctx, made == 0 ? CodeLanguage::Lua : made == 1 ? CodeLanguage::CSharp : CodeLanguage::Cpp);
        return;
    }
    setUpHelp(ctx);
    takeAnswers(ctx);
    // What there is to decide about the shown file is over the tabs, so that nothing comes between a tab and its text.
    if (File* f = shown()) {
        if (f->conflict) drawConflict(ctx, *f);
        drawSuggestion(*f);
    }
    const ImVec2 corner{std::floor(ImGui::GetCursorScreenPos().x), std::floor(ImGui::GetCursorScreenPos().y)}; // whole points: the tab and the text meet without a seam
    ImGui::SetCursorScreenPos(corner);
    drawTabs(ctx);
    drawNew(ctx);
    ImGui::SetCursorScreenPos({corner.x, corner.y + metrics().codeTabs});
    if (File* f = shown()) {
        if (!f->placed) { // what isn't the project's isn't for changing: the engine's headers, where a C++ mistake can lead
            const fs::path inside = f->path.lexically_relative(ctx.project ? ctx.project->root.lexically_normal() : fs::path());
            f->readOnly = !f->gone && (inside.empty() || *inside.begin() == "..");
            f->placed = true;
        }
        if (m_mix) mixProblems(*f);
        const float foot = metrics().fontCaption + 11.0f;
        const ImVec2 room = ImGui::GetContentRegionAvail(), min = ImGui::GetCursorScreenPos();
        const float map = mapWidth(ctx, room.x), left = map > 0.0f && ctx.codeLook.mapLeft ? map + 2.0f : 0.0f;
        const ImVec2 size{room.x - (map > 0.0f ? map + 2.0f : 0.0f), std::max(room.y - foot - all, 40.0f)}, from{min.x + left, min.y}, max{from.x + size.x, min.y + size.y};
        ImGui::GetWindowDrawList()->AddRectFilled(min, {min.x + room.x, max.y}, codeColors().background.u32()); // the text and its map are one surface
        ImGui::SetCursorScreenPos(from);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0.0f});
        drawText(ctx, *f, size);
        if (File* now = shown()) { // it may have been closed
            drawFind(*now, from, max);
            const float mapX = ctx.codeLook.mapLeft ? min.x : max.x + 2.0f;
            if (map > 0.0f) drawMap(ctx, *now, {mapX, min.y}, {mapX + map, max.y});
            ImGui::SetCursorScreenPos({min.x, max.y});
            drawFoot(*now);
            drawPick(*now, from, max);
        }
        if (all > 0.0f) {
            ImGui::SetCursorScreenPos({min.x, max.y + foot});
            drawSearch(ctx, all);
        }
        ImGui::PopStyleVar();
    }
    drawCloseDialog(ctx);
}

} // namespace ayana::editor
