// The font picker (D-103). See FontPicker.h.

#include "FontPicker.h"

#include "EditorCommands.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <iterator>

namespace ayana::editor {

namespace fs = std::filesystem;
using render::Embedding;
using render::FontFormat;

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// All, Serif, Sans, Monospace, Display.
bool inFilter(const render::FontFace& f, int filter) {
    const u8 k = f.familyClass;
    switch (filter) {
    case 1: return !f.monospace && ((k >= 1 && k <= 5) || k == 7);
    case 2: return !f.monospace && k == 8;
    case 3: return f.monospace;
    case 4: return k == 9 || k == 10 || k == 12;
    default: return true;
    }
}

// "Avenir Next Demi Bold" -> "AvenirNext-DemiBold": a file name for a copied face.
std::string fileStem(const render::FontFace& f) {
    std::string out;
    const auto add = [&](std::string_view s) {
        for (const char c : s)
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') out += c;
    };
    add(f.family);
    if (!f.style.empty()) {
        out += '-';
        add(f.style);
    }
    return out.empty() ? std::string("Font") : out;
}

std::string embeddingText(u16 fsType) {
    switch (render::embeddingOf(fsType)) {
    case Embedding::Installable: return "installable";
    case Embedding::Editable: return "editable";
    case Embedding::PreviewAndPrint: return "preview & print";
    case Embedding::Restricted: return "restricted: not to be embedded";
    }
    return "installable";
}

std::vector<u8> readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

void FontPicker::open(Target target) {
    m_target = std::move(target);
    m_open = true;
    m_appearing = true;
    m_error.clear();
    confirmed = false;
    m_selFamily.clear();
    m_selStyle = 0;
    tab = kProject;
}

void FontPicker::loadPendingFonts() {
    int budget = 4; // a few a frame: a big collection takes a moment to read
    while (!m_pending.empty() && budget-- > 0) {
        const auto [key, o] = m_pending.back();
        m_pending.pop_back();
        ImFontConfig cfg;
        cfg.FontNo = o.format == FontFormat::Collection ? static_cast<ImU32>(o.face.index) : 0u;
        ImFormatString(cfg.Name, IM_ARRAYSIZE(cfg.Name), "%s %s", o.face.family.c_str(), o.face.style.c_str());
        // ImGui's own reader (stb_truetype as well) takes the file; null if it can't.
        m_fonts[key] = ImGui::GetIO().Fonts->AddFontFromFileTTF(o.file.string().c_str(), 24.0f, &cfg);
    }
}

ImFont* FontPicker::preview(const std::filesystem::path& file) {
    if (const auto it = m_fonts.find(file.string() + "#0"); it != m_fonts.end()) return it->second;
    const render::FontFileInfo info = render::describeFontFile(file);
    return info.faces.empty() ? nullptr : preview(Option{.file = file, .asset = {}, .format = info.format, .face = info.faces.front()});
}

ImFont* FontPicker::preview(const Option& o) {
    const std::string key = o.file.string() + "#" + std::to_string(o.face.index);
    if (const auto it = m_fonts.find(key); it != m_fonts.end()) return it->second;
    if (m_fonts.size() + m_pending.size() >= 160) return nullptr; // enough fonts in memory: the rest in the UI font
    if (std::none_of(m_pending.begin(), m_pending.end(), [&](const auto& p) { return p.first == key; }))
        m_pending.emplace_back(key, o);
    return nullptr;
}

std::vector<FontPicker::Family> FontPicker::group(std::vector<Option> options) {
    std::vector<Family> out;
    std::stable_sort(options.begin(), options.end(), [](const Option& a, const Option& b) {
        return lower(a.face.family) < lower(b.face.family);
    });
    for (Option& o : options) {
        if (out.empty() || out.back().name != o.face.family) out.push_back({o.face.family, {}});
        out.back().styles.push_back(std::move(o));
    }
    // "Regular" first, then by name.
    for (Family& f : out)
        std::stable_sort(f.styles.begin(), f.styles.end(), [](const Option& a, const Option& b) {
            const bool ra = a.face.style == "Regular", rb = b.face.style == "Regular";
            return ra != rb ? ra : a.face.style < b.face.style;
        });
    return out;
}

std::vector<FontPicker::Family>& FontPicker::families(EditorContext& ctx, int which) {
    if (which == kProject) {
        const u64 version = ctx.assets ? ctx.assets->version() : 0;
        if (version != m_projectVersion) {
            m_projectVersion = version;
            std::vector<Option> options;
            if (ctx.assets)
                for (const assets::AssetInfo* a : ctx.assets->all()) {
                    if (a->type != assets::AssetType::Font) continue;
                    const fs::path file = ctx.assets->absolutePath(a->path);
                    const render::FontFileInfo info = render::describeFontFile(file);
                    // Only a file's first face is used (stb_truetype): faces are copied out on import.
                    if (!info.faces.empty()) options.push_back({file, a->path, info.format, info.faces.front()});
                }
            m_project = group(std::move(options));
        }
        return m_project;
    }
    if (which == kSystem) {
        if (!m_systemReady) {
            if (!m_scan.valid())
                m_scan = std::async(std::launch::async, [folders = systemFolders] { return render::findInstalledFonts(folders); });
            if (m_scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                std::vector<Option> options;
                for (render::InstalledFont& f : m_scan.get()) options.push_back({f.file, {}, f.format, f.face});
                m_system = group(std::move(options));
                m_systemReady = true;
                usize faces = 0;
                for (const Family& f : m_system) faces += f.styles.size();
                log::info("Fonts: {} families ({} styles) installed on this computer", m_system.size(), faces);
            }
        }
        return m_system;
    }
    return m_import;
}

std::vector<const FontPicker::Family*> FontPicker::shown(EditorContext& ctx) {
    std::vector<const Family*> out;
    const std::string query = lower(m_search);
    for (const Family& f : families(ctx, tab)) {
        if (!query.empty() && lower(f.name).find(query) == std::string::npos) continue;
        if (std::none_of(f.styles.begin(), f.styles.end(), [&](const Option& o) { return inFilter(o.face, m_filter); }))
            continue;
        out.push_back(&f);
    }
    return out;
}

usize FontPicker::familyCount() {
    // Without a context only the cached lists count (the checks call draw first).
    usize n = 0;
    const std::vector<Family>& list = tab == kProject ? m_project : tab == kSystem ? m_system : m_import;
    const std::string query = lower(m_search);
    for (const Family& f : list) n += query.empty() || lower(f.name).find(query) != std::string::npos;
    return n;
}

bool FontPicker::select(std::string_view family, std::string_view style) {
    const std::vector<Family>& list = tab == kProject ? m_project : tab == kSystem ? m_system : m_import;
    for (const Family& f : list) {
        if (f.name != family) continue;
        m_selFamily = f.name;
        m_selStyle = 0;
        for (usize i = 0; i < f.styles.size(); ++i)
            if (f.styles[i].face.style == style) m_selStyle = static_cast<int>(i);
        confirmed = false;
        return true;
    }
    return false;
}

const FontPicker::Option* FontPicker::selection(EditorContext& ctx) {
    for (const Family& f : families(ctx, tab))
        if (f.name == m_selFamily && !f.styles.empty())
            return &f.styles[static_cast<usize>(std::clamp(m_selStyle, 0, static_cast<int>(f.styles.size()) - 1))];
    return nullptr;
}

void FontPicker::addImported(const std::vector<std::string>& files) {
    std::vector<Option> options;
    for (Family& f : m_import)
        for (Option& o : f.styles) options.push_back(std::move(o));
    for (const std::string& path : files) {
        const render::FontFileInfo info = render::describeFontFile(path);
        if (info.faces.empty()) {
            m_error = std::format("{} isn't a font Ayana can read (TrueType, OpenType or a collection)",
                                  fs::path(path).filename().string());
            continue;
        }
        for (const render::FontFace& face : info.faces) options.push_back({path, {}, info.format, face});
        if (m_selFamily.empty()) m_selFamily = info.faces.front().family;
    }
    m_import = group(std::move(options));
    tab = kImport;
}

std::string FontPicker::addDefaultFont(EditorContext& ctx) {
    if (!ctx.assets || defaultFontData.empty()) return "no project is open";
    const fs::path dir = ctx.assets->absolutePath("Fonts");
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path font = dir / "Inter-Regular.ttf", license = dir / "Inter-OFL.txt";
    ctx.commands->beginStep("Add Font Inter");
    for (const auto& [path, data] : {std::pair{font, defaultFontData}, std::pair{license, defaultFontLicense}}) {
        if (fs::exists(path, ec)) continue;
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()),
                                                    static_cast<std::streamsize>(data.size()));
        ctx.commands->recordCreated(path);
    }
    ctx.commands->endStep();
    if (ctx.assetOps.refresh) ctx.assetOps.refresh();
    log::info("Added Fonts/Inter-Regular.ttf and its license (SIL Open Font License)");
    return {};
}

std::string FontPicker::commit(EditorContext& ctx) {
    const Option* o = selection(ctx);
    if (!o) return "choose a font";
    if (!o->asset.empty()) { // already in the project
        if (m_target.apply) m_target.apply(o->asset, m_target.crisp);
        m_open = false;
        return {};
    }
    if (!ctx.assets) return "no project is open";
    if (render::embeddingOf(o->face.fsType) == Embedding::Restricted) return "the font's file forbids embedding it";
    if (!confirmed) return "confirm that you have the right to include the font";
    std::vector<u8> data = readAll(o->file);
    if (o->format == FontFormat::Collection) data = render::extractFontFace(data, o->face.index);
    if (data.empty() || !render::Font::fromMemory(data)) return "the font can't be read";
    const bool cff = data.size() >= 4 && std::equal(data.begin(), data.begin() + 4, "OTTO");
    const fs::path dir = ctx.assets->absolutePath("Fonts");
    std::error_code ec;
    fs::create_directories(dir, ec);
    const std::string stem = fileStem(o->face), ext = cff ? ".otf" : ".ttf";
    fs::path to = dir / (stem + ext);
    for (int n = 2; fs::exists(to, ec); ++n) to = dir / std::format("{} {}{}", stem, n, ext);
    ctx.commands->beginStep("Add Font " + o->face.family);
    {
        std::ofstream out(to, std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out) {
            ctx.commands->endStep();
            return "can't write " + to.string();
        }
    }
    ctx.commands->recordCreated(to);
    if (ctx.assetOps.refresh) ctx.assetOps.refresh();
    const std::string asset = "Fonts/" + to.filename().string();
    if (m_target.apply) m_target.apply(asset, m_target.crisp);
    ctx.commands->endStep();
    log::info("Added {} ({} {}) to the project", asset, o->face.family, o->face.style);
    m_open = false;
    return {};
}

void FontPicker::draw(EditorContext& ctx) {
    if (!m_open) {
        if (ImGui::IsPopupOpen("Fonts##fontPicker")) ImGui::CloseCurrentPopup();
        return;
    }
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (m_appearing) {
        ImGui::OpenPopup("Fonts##fontPicker");
        if (!m_target.current.empty()) {
            for (const Family& f : families(ctx, kProject))
                for (usize i = 0; i < f.styles.size(); ++i)
                    if (f.styles[i].asset == m_target.current) {
                        m_selFamily = f.name;
                        m_selStyle = static_cast<int>(i);
                    }
        }
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 size{std::min(1240.0f, vp->Size.x - 60.0f), std::min(860.0f, vp->Size.y - 60.0f)};
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20.0f, 16.0f});
    const bool visible = ui::beginDialog("Fonts##fontPicker", &m_open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    m_appearing = false;
    if (!visible) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        // Next to the title: what it's for.
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float titleW = ui::textSize(fonts().semibold, m.fontUi + 2.5f, "Fonts").x;
        const std::string sub = m_target.forWhat.empty() ? std::string("Choose a font")
                                                         : std::format("Choose a font for “{}”", m_target.forWhat);
        const ImVec2 ss = ui::textSize(fonts().regular, m.fontUi + 1.0f, sub);
        ui::drawText(dl, fonts().regular, m.fontUi + 1.0f, {p.x + titleW + 10.0f, IM_ROUND(p.y - 36.0f + (26.0f - ss.y) * 0.5f)},
                     c.textSecondary.u32(), sub);
    }

    // Tabs and search.
    const std::string projectLabel = std::format("Project {}", families(ctx, kProject).size());
    const char* const labels[] = {projectLabel.c_str(), "System", "Import"};
    const float rowH = m.fieldHeight + 6.0f;
    int t = tab;
    if (ui::segmented("##fontTabs", labels, t, rowH, 92.0f)) {
        tab = t;
        confirmed = false;
        m_selFamily.clear();
        m_selStyle = 0;
    }
    ImGui::SameLine(0.0f, 12.0f);
    const char* hint = tab == kSystem ? "Search fonts installed on this computer" : "Search fonts";
    ui::searchField("##fontSearch", m_search, sizeof(m_search), hint, ImGui::GetContentRegionAvail().x, rowH);
    ImGui::Dummy({0.0f, 6.0f});
    // Filter chips.
    const char* const chips[] = {"All", "Serif", "Sans", "Monospace", "Display"};
    for (int i = 0; i < 5; ++i) {
        if (i) ImGui::SameLine(0.0f, 6.0f);
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontUi + 0.5f, chips[i]);
        const ImVec2 cs{ts.x + 24.0f, m.fieldHeight + 2.0f};
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##chip", cs)) m_filter = i;
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(cp, {cp.x + cs.x, cp.y + cs.y}, m_filter == i ? c.bgSelected.u32() : hovered ? c.bgHover.u32() : c.bgRaised.u32(),
                          cs.y * 0.5f);
        ui::drawText(dl, fonts().medium, m.fontUi + 0.5f, {cp.x + 12.0f, IM_ROUND(cp.y + (cs.y - ts.y) * 0.5f)},
                     m_filter == i ? c.textOnSelected.u32() : c.textSecondary.u32(), chips[i]);
    }
    ImGui::Dummy({0.0f, 8.0f});

    const float footer = 52.0f;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float listW = std::floor(avail.x * 0.58f);
    drawList(ctx, {listW, avail.y - footer});
    ImGui::SameLine(0.0f, 16.0f);
    drawDetail(ctx, {avail.x - listW - 16.0f, avail.y - footer});

    // Footer.
    ImGui::Dummy({0.0f, 8.0f});
    const ImVec2 fp = ImGui::GetCursorScreenPos();
    const std::string note = !m_error.empty() ? m_error : "Variable fonts use their default style.";
    ui::drawText(dl, fonts().regular, m.fontUi, {fp.x, fp.y + 12.0f}, m_error.empty() ? c.textMuted.u32() : c.statusError.u32(), note);
    const Option* sel = selection(ctx);
    const bool outside = sel && sel->asset.empty();
    const bool restricted = sel && render::embeddingOf(sel->face.fsType) == Embedding::Restricted;
    const char* action = !sel || !outside ? "Use Font" : "Add to Project";
    const float bw = ui::textSize(fonts().semibold, m.fontUi + 1.0f, action).x + 36.0f;
    const float right = fp.x + ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorScreenPos({right - bw - 96.0f, fp.y + 2.0f});
    if (ui::secondaryButton("##fontCancel", nullptr, "Cancel", {84.0f, m.fieldHeight + 10.0f})) m_open = false;
    ImGui::SetCursorScreenPos({right - bw, fp.y + 2.0f});
    const bool enabled = sel && (!outside || (confirmed && !restricted));
    ImGui::BeginDisabled(!enabled);
    if (ui::primaryButton("##fontAdd", nullptr, action, {bw, m.fieldHeight + 10.0f})) m_error = commit(ctx);
    ImGui::EndDisabled();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) m_open = false;
    if (!m_open) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void FontPicker::drawList(EditorContext& ctx, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::BeginChild("##fontList", size, ImGuiChildFlags_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::vector<const Family*> list = shown(ctx);
    const float w = ImGui::GetContentRegionAvail().x;
    const auto empty = [&](const char* text) {
        ImGui::Dummy({0.0f, 20.0f});
        ImGui::PushTextWrapPos(w - 20.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    };
    if (tab == kSystem && !m_systemReady) empty("Looking for the fonts installed on this computer...");
    else if (tab == kProject && families(ctx, kProject).empty()) {
        empty("This project has no fonts yet. Text uses its first font; Inter, under the SIL Open Font License, "
              "is free to ship in a game.");
        ImGui::Dummy({0.0f, 6.0f});
        if (ui::primaryButton("##addInter", icons::kPlus, "Add Inter", {120.0f, m.fieldHeight + 8.0f}))
            m_error = addDefaultFont(ctx);
    } else if (list.empty()) empty(tab == kImport ? "Choose font files below." : "No fonts match.");
    const std::string sample = m_sample[0] ? std::string(m_sample)
                                           : (ctx.projectName.empty() ? std::string("Ayana") : ctx.projectName) + " 0123";
    const float rowH = 50.0f;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(list.size()), rowH);
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const Family& f = *list[static_cast<usize>(i)];
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##row", {w, rowH})) {
                if (m_selFamily != f.name) {
                    m_selFamily = f.name;
                    m_selStyle = 0;
                    confirmed = false;
                }
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool selected = f.name == m_selFamily;
            if (selected || hovered)
                dl->AddRectFilled(p, {p.x + w, p.y + rowH}, selected ? c.bgRaised.u32() : c.bgHover.u32(), m.radiusButton);
            const float cy = p.y + rowH * 0.5f;
            const ImVec2 ns = ui::textSize(fonts().regular, m.fontUi + 1.5f, f.name);
            dl->PushClipRect(p, {p.x + w * 0.3f - 8.0f, p.y + rowH}, true);
            ui::drawText(dl, fonts().regular, m.fontUi + 1.5f, {p.x + 14.0f, IM_ROUND(cy - ns.y * 0.5f)}, c.textPrimary.u32(), f.name);
            dl->PopClipRect();
            const Option& first = f.styles.front();
            ImFont* font = preview(first);
            const float ps = 26.0f;
            const ImVec2 sp{p.x + w * 0.3f, cy};
            dl->PushClipRect({sp.x, p.y}, {p.x + w - 120.0f, p.y + rowH}, true);
            if (font) ui::drawText(dl, font, ps, {sp.x, IM_ROUND(cy - ui::textSize(font, ps, sample).y * 0.5f)}, c.textPrimary.u32(), sample);
            else ui::drawText(dl, fonts().regular, m.fontUi, {sp.x, IM_ROUND(cy - 8.0f)}, c.textFaint.u32(), "...");
            dl->PopClipRect();
            // Styles and the file type.
            const std::string styles = f.styles.size() == 1 ? "1 style" : std::format("{} styles", f.styles.size());
            const char* kind = toString(first.format);
            const ImVec2 ks = ui::textSize(fonts().monoMedium, m.fontMono, kind);
            const ImVec2 ka{p.x + w - ks.x - 22.0f, cy - 9.0f};
            dl->AddRectFilled(ka, {ka.x + ks.x + 10.0f, ka.y + 18.0f}, c.bgBadge.u32(), m.radiusChip);
            ui::drawText(dl, fonts().monoMedium, m.fontMono, {ka.x + 5.0f, IM_ROUND(cy - ks.y * 0.5f)}, c.textSecondary.u32(), kind);
            const ImVec2 ss = ui::textSize(fonts().regular, m.fontUi, styles);
            ui::drawText(dl, fonts().regular, m.fontUi, {ka.x - ss.x - 10.0f, IM_ROUND(cy - ss.y * 0.5f)}, c.textMuted.u32(), styles);
        }
    if (tab == kImport) {
        // Choose files (the editor has no drag and drop of files from the system yet).
        ImGui::Dummy({0.0f, 8.0f});
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 box{w, 70.0f};
        ImGui::InvisibleButton("##importBox", box);
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked() && browse)
            browse([this](std::vector<std::string> files) {
                if (!files.empty()) addImported(files);
            });
        dl->AddRect(p, {p.x + box.x, p.y + box.y}, hovered ? c.accent.u32() : c.borderDashed.u32(), m.radiusButton, 1.0f);
        const char* text = "Choose .ttf, .otf or .ttc files...";
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontUi + 1.0f, text);
        ui::drawIcon(dl, icons::kUpload, {p.x + (box.x - ts.x) * 0.5f - 14.0f, p.y + box.y * 0.5f}, m.iconSize, c.textSecondary.u32());
        ui::drawText(dl, fonts().medium, m.fontUi + 1.0f, {p.x + (box.x - ts.x) * 0.5f, IM_ROUND(p.y + (box.y - ts.y) * 0.5f)},
                     c.textSecondary.u32(), text);
    }
    ImGui::EndChild();
}

void FontPicker::drawDetail(EditorContext& ctx, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgWindow.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18.0f, 16.0f});
    ImGui::BeginChild("##fontDetail", size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Option* o = selection(ctx);
    const float w = ImGui::GetContentRegionAvail().x;
    if (!o) {
        ui::text("Choose a font on the left.", fonts().regular, m.fontUi + 1.0f, c.textMuted.u32());
        ImGui::EndChild();
        return;
    }
    // Family and style.
    const Family* family = nullptr;
    for (const Family& f : families(ctx, tab))
        if (f.name == m_selFamily) family = &f;
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ui::drawText(dl, fonts().semibold, m.fontUi + 3.0f, {p.x, p.y + 4.0f}, c.textPrimary.u32(), o->face.family);
        ImGui::SetCursorScreenPos({p.x + w - 140.0f, p.y});
        ImGui::SetNextItemWidth(140.0f);
        if (ui::beginCombo("##style", o->face.style.c_str())) {
            for (usize i = 0; family && i < family->styles.size(); ++i)
                if (ui::comboItem(family->styles[i].face.style.c_str(), static_cast<int>(i) == m_selStyle)) {
                    m_selStyle = static_cast<int>(i);
                    confirmed = false;
                }
            ui::endCombo();
        }
        ImGui::SetCursorScreenPos({p.x, p.y + 38.0f});
    }
    // Previews.
    if (ImFont* font = preview(*o)) {
        const std::string name = ctx.projectName.empty() ? std::string("Ayana") : ctx.projectName;
        std::string upper = name;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->PushClipRect(p, {p.x + w, p.y + 200.0f}, true);
        ui::drawText(dl, font, 44.0f, p, c.accentText.u32(), upper);
        ui::drawText(dl, font, 22.0f, {p.x, p.y + 56.0f}, c.textPrimary.u32(),
                     m_sample[0] ? std::string(m_sample) : std::string("The quick brown fox jumps over the lazy dog"));
        ui::drawText(dl, font, 15.0f, {p.x, p.y + 96.0f}, c.textSecondary.u32(), "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        ui::drawText(dl, font, 15.0f, {p.x, p.y + 118.0f}, c.textSecondary.u32(), "abcdefghijklmnopqrstuvwxyz");
        ui::drawText(dl, font, 15.0f, {p.x, p.y + 140.0f}, c.textSecondary.u32(), "0123456789 !?&@#$%()");
        dl->PopClipRect();
        ImGui::Dummy({w, 170.0f});
    } else {
        ImGui::Dummy({w, 170.0f});
    }
    ui::searchField("##sample", m_sample, sizeof(m_sample), "Type to preview your own text...", w, m.fieldHeight + 6.0f);
    ImGui::Dummy({0.0f, 6.0f});
    bool crisp = m_target.crisp;
    if (ui::checkbox("##crisp", crisp)) m_target.crisp = crisp;
    ImGui::SameLine(0.0f, 8.0f);
    ui::text("Crisp pixels (no smoothing)", fonts().regular, m.fontUi + 0.5f, c.textPrimary.u32());

    // The file.
    ImGui::Dummy({0.0f, 10.0f});
    ImGui::GetWindowDrawList()->AddLine(ImGui::GetCursorScreenPos(), {ImGui::GetCursorScreenPos().x + w, ImGui::GetCursorScreenPos().y},
                                        c.borderPanel.u32());
    ImGui::Dummy({0.0f, 10.0f});
    const auto row = [&](const char* label, const std::string& value, ImU32 color, ImFont* f) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ui::drawText(dl, fonts().regular, m.fontUi + 0.5f, p, c.textSecondary.u32(), label);
        ui::drawText(dl, f, m.fontUi + 0.5f, {p.x + 104.0f, p.y}, color, value);
        ImGui::Dummy({w, 22.0f});
    };
    std::string file = o->asset.empty() ? o->file.filename().string() : o->asset;
    if (o->format == FontFormat::Collection) file += std::format(" · face {}", o->face.index);
    row("File", file, c.textPrimary.u32(), fonts().path);
    const Embedding emb = render::embeddingOf(o->face.fsType);
    row("Embedding", "The file says: " + embeddingText(o->face.fsType),
        emb == Embedding::Installable ? c.textPrimary.u32() : emb == Embedding::Restricted ? c.statusError.u32() : c.statusWarning.u32(),
        fonts().regular);

    if (o->asset.empty()) {
        ImGui::Dummy({0.0f, 8.0f});
        // The warning: what's installed on a computer isn't usually yours to ship.
        const char* warning =
            emb == Embedding::Restricted
                ? "This font's file forbids embedding it, so Ayana won't copy it into a game."
                : tab == kSystem
                      ? "A font installed on your computer often can't legally be shipped inside a game. The setting "
                        "stored in the file is not a license. Check the font's license first."
                      : "Check the font's license before you ship it inside a game. The setting stored in the file "
                        "is not a license.";
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float tw = w - 48.0f;
        const ImVec2 ts = fonts().regular->CalcTextSizeA(m.fontUi + 0.5f, FLT_MAX, tw, warning);
        const float boxH = ts.y + 24.0f;
        dl->AddRectFilled(p, {p.x + w, p.y + boxH}, c.statusWarningRowBg.u32(), m.radiusButton);
        dl->AddRect(p, {p.x + w, p.y + boxH}, c.statusWarning.withAlpha(0.6f).u32(), m.radiusButton, 1.0f);
        ui::drawIcon(dl, icons::kTriangleAlert, {p.x + 20.0f, p.y + 22.0f}, m.iconSize, c.statusWarning.u32());
        dl->AddText(fonts().regular, m.fontUi + 0.5f, {p.x + 38.0f, p.y + 12.0f}, c.textPrimary.u32(), warning, nullptr, tw);
        ImGui::Dummy({w, boxH + 10.0f});
        if (emb != Embedding::Restricted) {
            ui::checkbox("##confirm", confirmed);
            ImGui::SameLine(0.0f, 8.0f);
            ui::text("I have the right to include this font in my game", fonts().regular, m.fontUi + 0.5f, c.textPrimary.u32());
            ImGui::Dummy({0.0f, 4.0f});
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
            ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
            ImGui::TextUnformatted(o->format == FontFormat::Collection
                                       ? "Adding copies this style into Assets/Fonts as a file of its own, so the game looks "
                                         "the same on every computer."
                                       : "Adding copies the file to Assets/Fonts, so the game looks the same on every computer.");
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::EndChild();
}

} // namespace ayana::editor
