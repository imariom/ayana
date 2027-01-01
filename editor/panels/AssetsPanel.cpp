#include "AssetsPanel.h"
#include <ayana/scene/Components.h>
#include <unordered_map>
#include <ayana/scene/Ui.h>
#include <ayana/render/Font.h>

#include "../app/EditorCommands.h"

#include "../app/BuiltinAssets.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/ObjectKinds.h"
#include "../app/References.h"
#include "../app/Widgets.h"
#include "HierarchyPanel.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <utility>
#include <format>
#include <string>
#include <string_view>

namespace ayana::editor {

using assets::AssetInfo;
using assets::AssetType;

namespace {

bool containsNoCase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != hay.end();
}

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string humanSize(u64 bytes) {
    if (bytes < 1024) return std::format("{} B", bytes);
    if (bytes < 1024 * 1024) return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
    return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}


// Thumbnail content inside [min, max].
void drawAssetThumbnail(ImDrawList* dl, EditorContext& ctx, const AssetInfo& a, ImVec2 min, ImVec2 max) {
    const ThemeMetrics& m = metrics();
    const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    const float s = max.x - min.x;
    if (a.type == AssetType::Texture && ctx.textures) {
        if (const render::CachedTexture* t = ctx.textures->get(a.path); t && !t->failed) {
            if (const ImTextureID native = ui::texture(t->preview)) {
                // Fit inside the tile, keeping the aspect ratio.
                const float pad = 8.0f;
                const float aw = s - pad * 2.0f;
                const float aspect = static_cast<float>(t->width) / static_cast<float>(t->height);
                const ImVec2 size = aspect >= 1.0f ? ImVec2{aw, aw / aspect} : ImVec2{aw * aspect, aw};
                const ImVec2 p0{center.x - size.x * 0.5f, center.y - size.y * 0.5f};
                dl->AddImage(native, p0, {p0.x + size.x, p0.y + size.y});
                return;
            }
        }
    }
    if (a.type == AssetType::Model) {
        if (const ImTextureID native = ui::texture(ctx.modelThumbnail(a.path))) {
            dl->AddImageRounded(native, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE, metrics().radiusButton);
            return;
        }
    }
    if (a.type == AssetType::Script) {
        // Scripts without a thumbnail show the language glyph large in its color (STYLE.md).
        ImFont* mono = fonts().monoMedium;
        const float fs = s * 0.26f;
        const bool cs = a.extension == "cs";
        const char* glyph = cs ? "C#" : "Lua";
        const ImVec2 ts = ui::textSize(mono, fs, glyph);
        ui::drawText(dl, mono, fs, {IM_ROUND(center.x - ts.x * 0.5f), IM_ROUND(center.y - ts.y * 0.5f)},
                     cs ? colors().iconCSharp.u32() : colors().iconLua.u32(), glyph);
        return;
    }
    ui::drawIcon(dl, assetTypeIcon(a.type), center, s * (a.type == AssetType::Folder ? 0.42f : 0.38f), assetTypeColor(a.type));
    (void)m;
}

void drawBuiltinThumbnail(ImDrawList* dl, EditorContext& ctx, const BuiltinAsset& b, ImVec2 min, ImVec2 max) {
    const rhi::TextureHandle tex = b.kind == BuiltinAsset::Kind::Mesh       ? ctx.thumbnailShapes[static_cast<usize>(b.mesh)]
                                   : b.kind == BuiltinAsset::Kind::Material ? ctx.thumbnailMaterial
                                                                            : rhi::TextureHandle{};
    if (const ImTextureID native = ui::texture(tex)) {
        dl->AddImageRounded(native, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE,
                            metrics().radiusButton);
        return;
    }
    const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    const float s = max.x - min.x;
    if (b.kind == BuiltinAsset::Kind::Mesh) return ui::drawIcon(dl, icons::kMountain, center, s * 0.42f, colors().kindMesh.u32());
    if (b.kind == BuiltinAsset::Kind::Style) return ui::drawIcon(dl, icons::kSparkles, center, s * 0.38f, assetTypeColor(AssetType::Material));
    ImFont* mono = fonts().monoMedium;
    const float fs = s * 0.22f;
    const ImVec2 ts = ui::textSize(mono, fs, "Slang");
    ui::drawText(dl, mono, fs, {IM_ROUND(center.x - ts.x * 0.5f), IM_ROUND(center.y - ts.y * 0.5f)},
                 colors().iconCpp.u32(), "Slang");
}

// One tile: thumbnail and name. Returns true if clicked; sets doubleClicked.
bool tile(const char* id, float tileSize, bool selected, const std::string& name,
          const std::function<void(ImDrawList*, ImVec2, ImVec2)>& thumb, bool& doubleClicked) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float tileH = tileSize + m.fontUi + 9.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {tileSize, tileH});
    doubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled({p.x - 2, p.y - 2}, {p.x + tileSize + 2, p.y + tileH}, c.bgSelected.u32(), m.radiusButton);
    else if (hovered) dl->AddRectFilled({p.x - 2, p.y - 2}, {p.x + tileSize + 2, p.y + tileH}, c.bgHover.u32(), m.radiusButton);
    const ImVec2 t0{p.x + 2.0f, p.y + 2.0f};
    const ImVec2 t1{p.x + tileSize - 2.0f, p.y + tileSize - 2.0f};
    dl->AddRectFilled(t0, t1, c.bgRaised.u32(), m.radiusButton);
    dl->AddRect(t0, t1, c.borderControl.u32(), m.radiusButton);
    dl->PushClipRect(t0, t1, true);
    thumb(dl, t0, t1);
    dl->PopClipRect();
    if (selected) dl->AddRectFilled({p.x - 2, p.y + tileH - 2.0f}, {p.x + tileSize + 2, p.y + tileH}, c.brand.u32()); // as an active tab's line
    // Name (clipped to the tile).
    dl->PushClipRect({p.x - 2, p.y}, {p.x + tileSize + 2, p.y + tileH}, true);
    const ImVec2 ns = ui::textSize(fonts().regular, m.fontUi, name);
    ui::drawText(dl, fonts().regular, m.fontUi, {IM_ROUND(p.x + ImMax(0.0f, (tileSize - ns.x) * 0.5f)), p.y + tileSize + 3.0f},
                 selected ? c.textOnSelected.u32() : c.textPrimary.u32(), name);
    dl->PopClipRect();
    return clicked;
}

} // namespace

const char* assetTypeIcon(assets::AssetType t) {
    switch (t) {
    case AssetType::Folder: return icons::kFolder;
    case AssetType::Texture: return icons::kImage;
    case AssetType::Model: return icons::kBox;
    case AssetType::Script: return icons::kFileCode;
    case AssetType::Audio: return icons::kVolume;
    case AssetType::Scene: return icons::kCuboid;
    case AssetType::Prefab: return icons::kBox;
    case AssetType::Shader: return icons::kSparkles;
    case AssetType::Font: return icons::kType;
    case AssetType::Ui: return icons::kLayoutTemplate;
    case AssetType::Animation: return icons::kPlay;
    case AssetType::Animator: return icons::kGitBranch;
    case AssetType::Strings: return icons::kType;
    case AssetType::Material: return icons::kPaintBucket;
    case AssetType::Sky: return icons::kSun;
    case AssetType::NavMesh: return icons::kMap;
    case AssetType::Timeline: return icons::kFilm;
    case AssetType::Behavior:
    case AssetType::Flow: return icons::kNetwork;
    case AssetType::Terrain: return icons::kMountain;
    case AssetType::Data:
    case AssetType::Unknown: return icons::kFile;
    }
    return icons::kFile;
}

ImU32 assetTypeColor(assets::AssetType t) {
    const ThemeColors& c = colors();
    switch (t) {
    case AssetType::Folder: return c.iconFolder.u32();
    case AssetType::Script: return c.iconLua.u32();
    case AssetType::Flow:
    case AssetType::Shader: return c.iconCpp.u32();
    case AssetType::Scene:
    case AssetType::Prefab: return c.accentText.u32();
    default: return kindColor(assetKind(t)).u32(); // as the objects it's for (D-322)
    }
}

AssetsPanel::AssetsPanel() : Panel("Assets", "Assets", icons::kFolder) {}

std::vector<HeaderAction> AssetsPanel::headerActions() const {
    return {{icons::kLayoutGrid, "Grid view", !m_listView}, {icons::kList, "List view", m_listView}};
}

void AssetsPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_listView = false;
    if (index == 1) m_listView = true;
}

bool AssetsPanel::isSelected(const std::string& path) const {
    return m_selected == path || std::ranges::find(m_selection, path) != m_selection.end();
}

void AssetsPanel::click(const std::string& path) {
    const ImGuiIO& io = ImGui::GetIO();
    const auto from = std::ranges::find(m_order, m_selected), to = std::ranges::find(m_order, path);
    if (io.KeyShift && from != m_order.end() && to != m_order.end()) { // all between; the one it started from stays that
        m_selection = {std::min(from, to), std::max(from, to) + 1};
        return;
    }
    if (io.KeyCtrl) { // Cmd on macOS
        if (const auto it = std::ranges::find(m_selection, path); it == m_selection.end()) {
            m_selection.push_back(path);
            m_selected = path;
        } else {
            m_selection.erase(it);
            if (m_selected == path) m_selected = m_selection.empty() ? std::string() : m_selection.back();
        }
        return;
    }
    m_selected = path;
    m_selection = {path};
}

std::vector<std::filesystem::path> AssetsPanel::selectedFiles(EditorContext& ctx, const std::string& with) const {
    std::vector<std::filesystem::path> out;
    if (!ctx.assets || !ctx.assets->isOpen()) return out;
    if (!with.empty()) out.push_back(ctx.assets->absolutePath(with)); // first: what a field takes
    if (with.empty() || isSelected(with))
        for (const std::string& p : m_selection)
            if (p != with && ctx.assets->find(p)) out.push_back(ctx.assets->absolutePath(p));
    return out;
}

// Delete, Rename and Select All are about the files while this panel has the focus.
void AssetsPanel::panelCommands(EditorContext& ctx) {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) return;
    ctx.panelCommands.selectAll = [this] {
        m_selection = m_order;
        if (!m_order.empty() && !isSelected(m_selected)) m_selected = m_order.front();
    };
    const std::vector<std::filesystem::path> files = selectedFiles(ctx, {});
    if (files.empty()) return;
    ctx.panelCommands.remove = [this, files] { m_dialogs.remove(files); };
    if (files.size() == 1) ctx.panelCommands.rename = [this, file = files[0]] { m_dialogs.rename(file); };
}

void AssetsPanel::drawFolderRow(EditorContext& ctx, const std::string& path, const std::string& label, int depth,
                                bool hasChildren, const char* icon, ImU32 iconColor) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float rh = m.rowHeight;
    ImGui::PushID(path.c_str());
    const bool clicked = ImGui::InvisibleButton("##f", {w, rh});
    const bool hovered = ImGui::IsItemHovered();
    ui::debugRect("folder." + path);
    if (path != kEngineFolder && ctx.assets) {
        if (!path.empty()) dragFiles(ctx, {ctx.assets->absolutePath(path)});
        dropFilesInto(ctx, ctx.assets->absolutePath(path), m_later);
    }
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool selected = m_folder == path && m_search[0] == 0;
    ui::rowBackground(dl, p, {p.x + w, p.y + rh}, selected, hovered);
    const float x = p.x + 8.0f + static_cast<float>(depth) * m.treeIndent; // as the Hierarchy's rows
    const float cy = p.y + rh * 0.5f;
    const bool collapsed = m_collapsed.contains(path);
    if (hasChildren) {
        ui::rowChevron(dl, {x + 6.0f, cy}, !collapsed);
        if (clicked && ImGui::GetIO().MousePos.x < x + 12.0f) {
            if (collapsed) m_collapsed.erase(path);
            else m_collapsed.insert(path);
        }
    }
    ui::drawIcon(dl, icon, {x + 20.0f + m.iconSize * 0.5f, cy}, m.iconSize, iconColor);
    const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, label);
    ui::drawText(dl, fonts().regular, m.fontUi, {x + 28.0f + m.iconSize, IM_ROUND(cy - ts.y * 0.5f)},
                 selected ? c.textOnSelected.u32() : c.textPrimary.u32(), label);
    if (clicked && !(hasChildren && ImGui::GetIO().MousePos.x < x + 12.0f)) {
        m_folder = path;
        m_search[0] = 0;
    }
}

void AssetsPanel::drawFolderTree(EditorContext& ctx) {
    const ThemeColors& c = colors();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    if (ctx.assets && ctx.assets->isOpen()) {
        std::function<void(const std::string&, int)> recurse = [&](const std::string& folder, int depth) {
            for (const AssetInfo* a : ctx.assets->children(folder)) {
                if (a->type != AssetType::Folder) continue;
                bool hasSub = false;
                for (const AssetInfo* k : ctx.assets->children(a->path))
                    if (k->type == AssetType::Folder) hasSub = true;
                drawFolderRow(ctx, a->path, a->name, depth, hasSub, icons::kFolder, c.iconFolder.u32());
                if (hasSub && !m_collapsed.contains(a->path)) recurse(a->path, depth + 1);
            }
        };
        drawFolderRow(ctx, "", "Assets", 0, false, icons::kFolderOpen, c.iconFolder.u32());
        recurse("", 1);
    }
    drawFolderRow(ctx, kEngineFolder, "Engine", 0, false, icons::kBox, c.iconDefault.u32());
    ImGui::PopStyleVar();
}

void AssetsPanel::drawBreadcrumb(EditorContext&) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImFont* f = fonts().regular;
    const float fs = m.fontUi;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float rowH = m.fieldHeight;
    float x = p.x + 4.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto crumb = [&](const std::string& label, const std::string& target, bool last) {
        const ImVec2 ts = ui::textSize(f, fs, label);
        const ImRect r({x, p.y}, {x + ts.x, p.y + rowH});
        const bool hovered = !last && r.Contains(ImGui::GetIO().MousePos) && ImGui::IsWindowHovered();
        ui::drawText(dl, f, fs, {x, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)},
                     last ? c.textPrimary.u32() : hovered ? c.textPrimary.u32() : c.textMuted.u32(), label);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            m_folder = target;
            m_search[0] = 0;
        }
        x += ts.x + 4.0f;
        if (!last) {
            const ImVec2 ss = ui::textSize(f, fs, "/");
            ui::drawText(dl, f, fs, {x, IM_ROUND(p.y + (rowH - ss.y) * 0.5f)}, c.textFaint.u32(), "/");
            x += ss.x + 4.0f;
        }
    };
    if (m_search[0] != 0) {
        crumb("Search results", m_folder, true);
    } else if (m_folder == kEngineFolder) {
        crumb("Engine", kEngineFolder, true);
    } else {
        crumb("Assets", "", m_folder.empty());
        std::string acc;
        std::string_view rest = m_folder;
        while (!rest.empty()) {
            const auto slash = rest.find('/');
            const std::string part(rest.substr(0, slash));
            acc = acc.empty() ? part : acc + "/" + part;
            rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
            crumb(part, acc, rest.empty());
        }
    }
    ImGui::SetCursorScreenPos({x, p.y});
}

void AssetsPanel::drawContents(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();

    // Gather the entries to show.
    std::vector<const AssetInfo*> entries;
    const bool engine = m_folder == kEngineFolder && m_search[0] == 0;
    if (!engine && ctx.assets && ctx.assets->isOpen()) {
        if (m_search[0] != 0) {
            for (const AssetInfo* a : ctx.assets->all())
                if (a->type != AssetType::Folder && containsNoCase(a->path, m_search)) entries.push_back(a);
        } else {
            entries = ctx.assets->children(m_folder);
        }
    }
    std::vector<const BuiltinAsset*> builtins;
    for (const BuiltinAsset& b : builtinAssets())
        if (engine || (m_search[0] != 0 && containsNoCase(b.name, m_search))) builtins.push_back(&b);

    if (entries.empty() && builtins.empty()) {
        const char* msg = !ctx.assets ? "No project open. Start the editor with --project <dir>."
                          : m_search[0] ? "No assets match the search."
                                        : "This folder is empty. Add files to it on disk; they appear here.";
        ui::text(msg, fonts().regular, m.fontUi, c.textMuted.u32());
        return;
    }

    m_order.clear();
    for (const AssetInfo* a : entries) m_order.push_back(a->path);
    // Files drag into the Scene view, the Hierarchy and Inspector asset fields, and everything into other folders.
    const auto dragAndDrop = [&](const AssetInfo& a) {
        dragFiles(ctx, selectedFiles(ctx, a.path));
        if (a.type == AssetType::Folder) dropFilesInto(ctx, ctx.assets->absolutePath(a.path), m_later);
    };
    if (m_listView) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (const AssetInfo* a : entries) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const float rh = m.rowHeight;
            ImGui::PushID(a->path.c_str());
            if (ImGui::InvisibleButton("##row", {w, rh})) click(a->path);
            ui::debugRect("asset." + a->path);
            const bool hovered = ImGui::IsItemHovered();
            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_later = [this, &ctx, asset = *a] { openAsset(ctx, asset); };
            if (hovered) {
                ui::PathFont pathFont;
                ImGui::SetTooltip("%s", a->path.c_str());
            }
            dragAndDrop(*a);
            itemContextMenu(ctx, *a);
            ImGui::PopID();
            const bool sel = isSelected(a->path);
            ui::rowBackground(dl, p, {p.x + w, p.y + rh}, sel, hovered);
            const float cy = p.y + rh * 0.5f;
            ui::drawIcon(dl, assetTypeIcon(a->type), {p.x + 14.0f, cy}, m.iconSize, assetTypeColor(a->type));
            const std::string label = m_search[0] ? a->path : a->name + (a->extension.empty() ? "" : "." + a->extension);
            const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, label);
            ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 30.0f, IM_ROUND(cy - ts.y * 0.5f)},
                         sel ? c.textOnSelected.u32() : c.textPrimary.u32(), label);
            const std::string right = a->type == AssetType::Folder ? std::string("Folder")
                                                                    : std::format("{}  ·  {}", upper(a->extension), humanSize(a->size));
            const ImVec2 rs = ui::textSize(fonts().regular, m.fontCaption, right);
            ui::drawText(dl, fonts().regular, m.fontCaption, {p.x + w - rs.x - 10.0f, IM_ROUND(cy - rs.y * 0.5f)},
                         c.textFaint.u32(), right);
        }
        ImGui::PopStyleVar();
        return;
    }

    const float tileSize = m.assetTile;
    const float spacing = 10.0f;
    const float availW = ImGui::GetContentRegionAvail().x;
    const int perRow = std::max(1, static_cast<int>((availW + spacing) / (tileSize + spacing)));
    int shown = 0;
    auto place = [&] {
        if (shown % perRow != 0) ImGui::SameLine(0.0f, spacing);
        ++shown;
    };
    for (const AssetInfo* a : entries) {
        place();
        bool dbl = false;
        ImGui::PushID(a->path.c_str());
        if (tile("##tile", tileSize, isSelected(a->path), a->name,
                 [&](ImDrawList* dl, ImVec2 t0, ImVec2 t1) { drawAssetThumbnail(dl, ctx, *a, t0, t1); }, dbl))
            click(a->path);
        ui::debugRect("asset." + a->path);
        if (ImGui::IsItemHovered()) {
            ui::PathFont pathFont;
            if (a->type == AssetType::Texture && ctx.textures) {
                const render::CachedTexture* t = ctx.textures->get(a->path);
                ImGui::SetTooltip("%s\n%u x %u  ·  %s", a->path.c_str(), t ? t->width : 0u, t ? t->height : 0u,
                                  humanSize(a->size).c_str());
            } else {
                ImGui::SetTooltip("%s", a->path.c_str());
            }
        }
        dragAndDrop(*a);
        itemContextMenu(ctx, *a);
        ImGui::PopID();
        if (dbl) m_later = [this, &ctx, asset = *a] { openAsset(ctx, asset); };
    }
    for (const BuiltinAsset* b : builtins) {
        place();
        bool dbl = false;
        const std::string key = std::string("#builtin/") + b->name;
        ImGui::PushID(key.c_str());
        if (tile("##tile", tileSize, m_selected == key, b->name,
                 [&](ImDrawList* dl, ImVec2 t0, ImVec2 t1) { drawBuiltinThumbnail(dl, ctx, *b, t0, t1); }, dbl))
            m_selected = key;
        ui::debugRect("asset." + key);
        if (ImGui::IsItemHovered()) {
            if (ImGui::BeginTooltip()) {
                ImGui::PushTextWrapPos(320.0f);
                ImGui::Text("%s  ·  %s", b->name, builtinKindName(b->kind));
                ImGui::PushStyleColor(ImGuiCol_Text, c.textMuted.vec4());
                ImGui::TextUnformatted(b->about);
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        if (b->kind != BuiltinAsset::Kind::Shader && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
            ImGui::SetDragDropPayload(kPayloadBuiltin, b->name, std::string_view(b->name).size());
            ImGui::TextUnformatted(b->name);
            ImGui::EndDragDropSource();
        }
        // A double click adds a mesh to the scene, where Create would.
        if (dbl && b->kind == BuiltinAsset::Kind::Mesh) m_later = [&ctx, b] { ctx.commands->createBuiltin(b->name); };
        ImGui::PopID();
    }
}

void AssetsPanel::publishSelection(EditorContext& ctx) {
    m_published = m_selected.rfind("#", 0) == 0 ? std::string() : m_selected; // not the built-in ones
    ctx.selectedAsset = m_published;
}

void AssetsPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!ctx.assetsFolderRequest.empty()) { // e.g. --assets-folder
        m_folder = ctx.assetsFolderRequest;
        ctx.assetsFolderRequest.clear();
    }
    // Picked elsewhere (the command palette, Select Prefab Asset): select it here and show its folder.
    if (ctx.selectedAsset != m_published && ctx.assets && ctx.assets->find(ctx.selectedAsset)) {
        m_selected = ctx.selectedAsset;
        const auto slash = m_selected.find_last_of('/');
        m_folder = slash == std::string::npos ? std::string() : m_selected.substr(0, slash);
    }
    // A folder that disappeared on disk falls back to the root.
    if (!m_folder.empty() && m_folder != kEngineFolder && ctx.assets && !ctx.assets->find(m_folder)) m_folder.clear();

    if (!m_selected.empty() && std::ranges::find(m_selection, m_selected) == m_selection.end()) m_selection = {m_selected}; // set from elsewhere
    std::erase_if(m_selection, [&](const std::string& p) { return p != m_selected && ctx.assets && !ctx.assets->find(p); });
    panelCommands(ctx);
    // Files dropped on the panel from Finder or Explorer are copied into the folder that's shown.
    if (!ctx.droppedFiles.empty() && ctx.assets && ctx.assets->isOpen() && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        m_later = [&ctx, files = std::exchange(ctx.droppedFiles, {}), folder = ctx.assets->absolutePath(m_folder == kEngineFolder ? "" : m_folder)] {
            ctx.files.import(files, folder);
        };

    if (ctx.uiWorkspace && !m_allFiles) {
        drawUiAssets(ctx);
        publishSelection(ctx);
        drawDialogs(ctx);
        return;
    }
    // --- Top row: breadcrumb, search, Import ---
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x;
        const float rowH = m.fieldHeight;
        const float importW = 84.0f;
        const float actionsW = actionsWidth(); // grid / list view (D-080)
        const bool inFolder = !m_folder.empty() || m_search[0] != 0; // "Assets" alone repeats the tab
        if (inFolder) drawBreadcrumb(ctx);
        const float searchX = inFolder ? ImGui::GetCursorScreenPos().x + 12.0f : p.x;
        const float searchW = ImMax(120.0f, p.x + rowW - importW - actionsW - 18.0f - searchX);
        ImGui::SetCursorScreenPos({searchX, p.y});
        ui::searchField("##assetsearch", m_search, sizeof(m_search), "Search assets...", searchW, rowH);
        ImGui::SetCursorScreenPos({p.x + rowW - importW - actionsW - 6.0f, p.y});
        if (ui::secondaryButton("##import", icons::kUpload, "Import", {importW, rowH}) && ctx.assetOps.importFiles)
            ctx.assetOps.importFiles(m_folder == kEngineFolder ? std::string() : m_folder);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Copy files into this folder");
        ImGui::SetCursorScreenPos({p.x + rowW - actionsW, p.y});
        drawActions(ctx);
        if (ctx.uiWorkspace) { // back to the UI view
            ImGui::SetCursorScreenPos({p.x + rowW - importW - actionsW - 6.0f - 96.0f, p.y});
            if (ui::secondaryButton("##uiAssets", icons::kLayers, "UI assets", {90.0f, rowH})) m_allFiles = false;
        }
        ImGui::SetCursorScreenPos({p.x, p.y + rowH + 10.0f});
    }

    // --- Folder tree + contents ---
    const float folderW = 160.0f;
    ImGui::BeginChild("##folders", {folderW, 0}, ImGuiChildFlags_None);
    drawFolderTree(ctx);
    scrollWhileDragging();
    ImGui::EndChild();
    {
        const ImVec2 p = ImGui::GetItemRectMax();
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        dl->AddLine({p.x + 6.0f, ImGui::GetItemRectMin().y - 6.0f}, {p.x + 6.0f, w->Pos.y + w->Size.y}, c.borderPanel.u32());
    }
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::BeginChild("##contents", {0, 0}, ImGuiChildFlags_None);
    ui::debugRect("assets.contents", ImGui::GetWindowPos(), {ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y + ImGui::GetWindowHeight()});
    drawContents(ctx);
    scrollWhileDragging();
    // Right-click on empty space: create / import / reveal in this folder.
    if (m_folder != kEngineFolder && ctx.assets &&
        ui::beginPopupContextWindow("##folderCtx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        folderMenu(ctx);
        ui::endPopup();
    }
    ImGui::EndChild();
    publishSelection(ctx);
    ctx.currentAssetFolder = m_folder == kEngineFolder ? std::string() : m_folder;
    drawDialogs(ctx);
}

void AssetsPanel::drawUiAssets(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    // The top row: filter, then + UI Document, Add Font... and All files on the right.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x, rowH = m.fieldHeight;
        const float docW = 118.0f, fontW = 112.0f, allW = 86.0f;
        const float searchW = ImMax(140.0f, std::min(360.0f, rowW - docW - fontW - allW - 30.0f));
        ui::searchField("##uisearch", m_search, sizeof(m_search), "Filter UI assets", searchW, rowH);
        ImGui::SetCursorScreenPos({p.x + rowW - docW - fontW - allW - 12.0f, p.y});
        if (ui::secondaryButton("##newUi", icons::kPlus, "UI Document", {docW, rowH}) && ctx.assetOps.newUi)
            report(ctx.assetOps.newUi("UI"));
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("A new UI document in UI/");
        ImGui::SetCursorScreenPos({p.x + rowW - fontW - allW - 6.0f, p.y});
        if (ui::secondaryButton("##addFont", icons::kUpload, "Add Font...", {fontW, rowH}) && ctx.openFontPicker)
            ctx.openFontPicker("", "", false, [](const std::string&, bool) {}); // the picker copies it into the project
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Choose an installed font or a font file");
        ImGui::SetCursorScreenPos({p.x + rowW - allW, p.y});
        if (ui::secondaryButton("##allFiles", icons::kFolder, "All files", {allW, rowH})) m_allFiles = true;
        ImGui::SetCursorScreenPos({p.x, p.y + rowH + 10.0f});
    }
    if (!ctx.assets || !ctx.assets->isOpen()) {
        ui::emptyState(icons::kFolder, "No project open", "Open a project to see its assets.");
        return;
    }
    // UI documents, then fonts, then images; each with what it is in its tooltip (D-325).
    struct Item {
        const assets::AssetInfo* asset;
        std::string name, detail;
        int group;
    };
    static std::unordered_map<std::string, std::string> fontNames; // path -> "Inter SemiBold"
    // How the open scene uses each image (mockup 09): "9-slice" when an image draws it sliced, "N frames" when
    // it's a sprite sheet; else its size.
    std::unordered_map<std::string, std::string> uses;
    for (const scene::EntityId e : ctx.scene->all()) {
        if (const scene::UiImage* img = ctx.scene->get<scene::UiImage>(e); img && !img->texture.empty()) {
            if (img->mode == scene::UiImageMode::Sliced) uses[img->texture] = "9-slice";
            else if (img->columns * img->rows > 1 && !uses.contains(img->texture))
                uses[img->texture] = std::format("{} frames", img->columns * img->rows);
        }
        if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(e);
            sr && !sr->texture.empty() && sr->columns * sr->rows > 1 && !uses.contains(sr->texture))
            uses[sr->texture] = std::format("{} frames", sr->columns * sr->rows);
    }
    std::vector<Item> items;
    for (const assets::AssetInfo* a : ctx.assets->all()) {
        int group = -1;
        std::string name = a->name + (a->extension.empty() ? "" : "." + a->extension), detail;
        if (a->type == assets::AssetType::Ui) {
            group = 0;
            detail = "UI document";
            if (const scene::Scene* doc = ctx.prefabs ? ctx.prefabs->get(a->path) : nullptr; doc && !doc->roots().empty())
                if (const scene::UiRect* r = doc->get<scene::UiRect>(doc->roots().front());
                    r && (r->anchorMin != math::vec2{0, 0} || r->anchorMax != math::vec2{1, 1}))
                    detail = "UI component"; // a group of elements made reusable (Save as UI Component)
        } else if (a->type == assets::AssetType::Font) {
            group = 1;
            auto it = fontNames.find(a->path);
            if (it == fontNames.end()) {
                const render::FontFileInfo info = render::describeFontFile(ctx.assets->absolutePath(a->path));
                std::string n = info.faces.empty() ? a->name : info.faces.front().family + " " + info.faces.front().style;
                it = fontNames.emplace(a->path, std::move(n)).first;
            }
            name = it->second;
            detail = a->path == "Fonts/Inter-Regular.ttf" ? "Font" : "Font \xc2\xb7 imported"; // Inter comes with projects
        } else if (a->type == assets::AssetType::Texture) {
            group = 2;
            const render::CachedTexture* t = ctx.textures ? ctx.textures->get(a->path) : nullptr;
            if (const auto u = uses.find(a->path); u != uses.end()) detail = u->second;
            else if (t && !t->failed && t->frames.size() > 1) detail = std::format("{} frames", t->frames.size());
            else detail = t && !t->failed ? std::format("{} \xc3\x97 {}", t->width, t->height) : std::string("Image");
        }
        if (group < 0) continue;
        if (m_search[0] && !containsNoCase(a->path, m_search) && !containsNoCase(name, m_search)) continue;
        items.push_back({a, std::move(name), std::move(detail), group});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& x, const Item& y) {
        return x.group != y.group ? x.group < y.group : x.name < y.name;
    });
    ImGui::BeginChild("##uiAssets", {0, 0}, ImGuiChildFlags_None);
    if (items.empty())
        ui::text(m_search[0] ? "No UI assets match the filter." : "No UI documents, fonts or images yet.", fonts().regular, m.fontUi,
                 c.textMuted.u32());
    const float tileSize = m.assetTile, spacing = 10.0f;
    const int perRow = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (tileSize + spacing)));
    int shown = 0;
    m_order.clear();
    for (const Item& it : items) m_order.push_back(it.asset->path);
    for (const Item& it : items) {
        if (shown++ % perRow != 0) ImGui::SameLine(0.0f, spacing);
        const assets::AssetInfo& a = *it.asset;
        bool dbl = false;
        ImGui::PushID(a.path.c_str());
        if (tile("##tile", tileSize, isSelected(a.path), it.name,
                 [&](ImDrawList* dl, ImVec2 t0, ImVec2 t1) { drawAssetThumbnail(dl, ctx, a, t0, t1); }, dbl))
            click(a.path);
        ui::debugRect("asset." + a.path);
        if (ImGui::IsItemHovered()) {
            ui::PathFont pathFont;
            ImGui::SetTooltip("%s\n%s", a.path.c_str(), it.detail.c_str());
        }
        dragFiles(ctx, selectedFiles(ctx, a.path)); // onto the canvas or the UI Elements tree
        itemContextMenu(ctx, a);
        ImGui::PopID();
        if (dbl) m_later = [this, &ctx, asset = a] { openAsset(ctx, asset); };
    }
    ImGui::EndChild();
}

// A double click, and Open in the menu (EditorApp::openAsset for all but folders).
void AssetsPanel::openAsset(EditorContext& ctx, const assets::AssetInfo& a) {
    if (a.type == assets::AssetType::Folder) {
        m_folder = a.path;
        m_search[0] = 0;
        return;
    }
    m_selected = a.path;
    if (ctx.openAsset) ctx.openAsset(a.path);
}

void AssetsPanel::report(const std::string& error) {
    if (!error.empty()) log::error("{}", error);
}

// Create: what can be made in the folder that's shown.
void AssetsPanel::createItems(EditorContext& ctx) {
    const auto& ops = ctx.assetOps;
    const std::string folder = m_folder;
    const auto make = [&](const char* label, bool can, std::function<void()> run) {
        if (can && ui::menuItem(label)) m_later = std::move(run);
    };
    make("Folder", true, [&ops, folder] { report(ops.newFolder(folder)); });
    ui::menuSeparator();
    make("Scene", true, [&ops, folder] { report(ops.newScene(folder)); });
    make("UI Document", static_cast<bool>(ops.newUi), [&ops, folder] { report(ops.newUi(folder)); });
    ui::menuSeparator();
    make("Material", static_cast<bool>(ops.newMaterial), [&ctx, folder] {
        if (const std::string path = ctx.assetOps.newMaterial(folder, {}); path.empty()) log::error("Couldn't create the material");
        else ctx.selectedAsset = path; // the Inspector shows it
    });
    make("Shader", static_cast<bool>(ops.newShader), [&ctx, folder] {
        if (const std::string path = ctx.assetOps.newShader(folder); path.empty()) log::error("Couldn't create the shader");
        else ctx.selectedAsset = path;
    });
    make("Material Graph", static_cast<bool>(ops.newShaderGraph), [&ctx, folder] {
        if (const std::string path = ctx.assetOps.newShaderGraph(folder); path.empty()) log::error("Couldn't create the material graph");
        else if (ctx.openAsset) ctx.openAsset(path);
    });
    make("Animation Clip", static_cast<bool>(ops.newClip), [&ops, folder] {
        if (ops.newClip(folder).empty()) log::error("Couldn't create the animation clip");
    });
    make("Camera Picture", static_cast<bool>(ops.newPicture), [&ops, folder] {
        if (ops.newPicture(folder).empty()) log::error("Couldn't create the camera picture");
    });
    make("Look", static_cast<bool>(ops.newLook), [&ops, folder] {
        if (ops.newLook(folder).empty()) log::error("Couldn't create the look");
    });
    make("Animator", static_cast<bool>(ops.newAnimator), [&ops, folder] {
        if (ops.newAnimator(folder).empty()) log::error("Couldn't create the animator");
    });
    make("Terrain", static_cast<bool>(ops.newTerrain), [&ops, folder] {
        if (ops.newTerrain(folder).empty()) log::error("Couldn't create the terrain");
    });
    make("Timeline", static_cast<bool>(ops.newTimeline), [&ops, folder] {
        if (ops.newTimeline(folder).empty()) log::error("Couldn't create the timeline");
    });
    make("Behavior", static_cast<bool>(ops.newBehavior), [&ops, folder] {
        if (ops.newBehavior(folder).empty()) log::error("Couldn't create the behavior");
    });
    ui::menuSeparator();
    make("C# Script", static_cast<bool>(ctx.createCSharpScript), [&ctx, folder] {
        if (ctx.createCSharpScript("NewScript", folder).empty()) report("couldn't create the script");
    });
    make("Lua Script", true, [&ops, folder] { report(ops.newScript(folder)); });
    make("C++ Behaviour", static_cast<bool>(ctx.createCppBehaviour), [&ctx] {
        if (ctx.createCppBehaviour("NewBehaviour").empty()) report("couldn't create the behaviour");
    });
    if (ctx.flow.create && ui::beginMenu("Flow Graph")) { // no language is the usual one (D-311)
        for (const flow::Language l : {flow::Language::Lua, flow::Language::CSharp, flow::Language::Cpp})
            make(flow::languageName(l), true, [&ctx, folder, l] {
                if (const std::string path = ctx.flow.create(folder, l); path.empty()) log::error("Couldn't create the graph");
                else if (ctx.openAsset) ctx.openAsset(path);
            });
        ui::endMenu();
    }
}

// The end of both menus: bringing files in, and the project as a whole.
void AssetsPanel::projectItems(EditorContext& ctx, const assets::AssetInfo* a) {
    if (ui::menuItem("Refresh", "Mod+R")) m_later = [&ctx] { ctx.assetOps.refresh(); };
    if (a && ui::menuItem("Reimport", nullptr, false, a->type != assets::AssetType::Folder)) m_later = [&ctx, path = a->path] { ctx.assetOps.reimport(path); };
    if (ui::menuItem("Reimport All")) m_later = [&ctx] { ctx.assetOps.reimport({}); };
    if (ctx.assetOps.hasCSharpProject && ctx.assetOps.hasCSharpProject()) {
        ui::menuSeparator();
        if (ui::menuItem("Open C# Project")) ctx.assetOps.openCSharpProject();
    }
}

void AssetsPanel::folderMenu(EditorContext& ctx) {
    if (ui::beginMenu("Create")) {
        createItems(ctx);
        ui::endMenu();
    }
    if (ui::menuItem(ui::revealLabel())) ctx.assetOps.reveal(m_folder);
    if (ui::menuItem("Copy Path")) ImGui::SetClipboardText(ctx.assets->absolutePath(m_folder).string().c_str());
    ui::menuSeparator();
    if (ui::menuItem("Import New Asset...", "Mod+I")) m_later = [&ctx, folder = m_folder] { ctx.assetOps.importFiles(folder); };
    ui::menuSeparator();
    projectItems(ctx, nullptr);
}

void AssetsPanel::itemContextMenu(EditorContext& ctx, const assets::AssetInfo& a) {
    if (!ui::beginPopupContextItem("##assetCtx")) return;
    if (!isSelected(a.path)) m_selection = {a.path};
    m_selected = a.path;
    const bool several = m_selection.size() > 1;
    const bool folder = a.type == assets::AssetType::Folder, prefab = assets::isPrefabLike(a.type), uiDoc = a.type == assets::AssetType::Ui;
    if (ui::beginMenu("Create")) {
        createItems(ctx);
        ui::endMenu();
    }
    if (ui::menuItem(ui::revealLabel())) ctx.assetOps.reveal(a.path);
    if (ui::menuItem("Open")) m_later = [this, &ctx, asset = a] { openAsset(ctx, asset); };
    if (prefab && ui::menuItem(uiDoc ? "Add to Scene" : "Instantiate", nullptr, false, !ctx.playing)) ctx.commands->instantiatePrefab(a.path);
    if (a.type == assets::AssetType::Model && ctx.assetOps.newModelPrefab && ui::menuItem("Make Prefab of Its Parts"))
        m_makePrefabOf = a.path; // once the list is drawn: making it changes the list
    if (ui::menuItem(several ? std::format("Delete {} Files", m_selection.size()).c_str() : "Delete", "Del")) m_dialogs.remove(selectedFiles(ctx, a.path));
    if (ui::menuItem("Rename", "F2", false, !several)) m_dialogs.rename(ctx.assets->absolutePath(a.path));
    if (ui::menuItem("Copy Path")) ImGui::SetClipboardText(ctx.assets->absolutePath(a.path).string().c_str());
    ui::menuSeparator();
    if (ui::menuItem("Import New Asset...", "Mod+I")) m_later = [&ctx, folder = m_folder] { ctx.assetOps.importFiles(folder); };
    if (!folder) {
        ui::menuSeparator();
        if (ui::menuItem("Find References In Scene")) selectReferences(ctx, objectsUsing(ctx, a.path), a.name);
    }
    ui::menuSeparator();
    projectItems(ctx, &a);
    if (!folder) {
        ui::menuSeparator();
        if (ui::menuItem("Properties...")) {
            ctx.selectedAsset = a.path;
            ctx.inspectorRequest = true;
        }
    }
    ui::endPopup();
}

void AssetsPanel::drawDialogs(EditorContext& ctx) {
    if (const std::function<void()> run = std::exchange(m_later, nullptr)) run(); // it may change the list
    if (const std::string model = std::exchange(m_makePrefabOf, {}); !model.empty())
        if (const std::string made = ctx.assetOps.newModelPrefab(model); !made.empty()) m_selected = made;
    m_dialogs.draw(ctx);
}

} // namespace ayana::editor
