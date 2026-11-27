#include "AssetsPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace ayana::editor {

namespace {

enum class AssetKind { Mesh, Material, Scene, Shader };

struct AssetEntry {
    const char* name;
    const char* type;
    AssetKind kind;
    int folder;
};

constexpr std::array<const char*, 7> kFolders = {"Models", "Materials", "Textures", "Scenes", "Scripts", "Shaders", "Audio"};

constexpr std::array<AssetEntry, 8> kAssets = {{
    {"Cube", "MESH", AssetKind::Mesh, 0},
    {"Sphere", "MESH", AssetKind::Mesh, 0},
    {"Default", "MAT", AssetKind::Material, 1},
    {"Main", "SCENE", AssetKind::Scene, 3},
    {"mesh_pbr", "SLANG", AssetKind::Shader, 5},
    {"grid", "SLANG", AssetKind::Shader, 5},
    {"sky", "SLANG", AssetKind::Shader, 5},
    {"tonemap", "SLANG", AssetKind::Shader, 5},
}};

bool containsNoCase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != hay.end();
}

void drawThumbnail(ImDrawList* dl, const AssetEntry& a, ImVec2 min, ImVec2 max, const EditorContext& ctx) {
    const ThemeColors& c = colors();
    // Rendered previews (EditorApp::renderThumbnails) when available.
    rhi::TextureHandle tex;
    if (a.kind == AssetKind::Mesh) tex = std::string_view(a.name) == "Cube" ? ctx.thumbnailCube : ctx.thumbnailSphere;
    if (a.kind == AssetKind::Material) tex = ctx.thumbnailMaterial;
    if (void* native = tex ? ctx.device->nativeTexture(tex) : nullptr) {
        dl->AddImageRounded(reinterpret_cast<ImTextureID>(native), min, max, {0, 0}, {1, 1}, IM_COL32_WHITE,
                            metrics().radiusButton);
        return;
    }
    const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    const float s = max.x - min.x;
    switch (a.kind) {
    case AssetKind::Mesh: ui::drawIcon(dl, icons::kBox, center, s * 0.48f, c.iconDefault.u32()); break;
    case AssetKind::Material: {
        // Shaded sphere preview.
        const float r = s * 0.34f;
        for (int i = 10; i >= 0; --i) {
            const float t = static_cast<float>(i) / 10.0f;
            const ImVec4 base{0.80f, 0.42f, 0.22f, 1.0f};
            const float k = 0.35f + 0.65f * (1.0f - t);
            dl->AddCircleFilled({center.x - r * 0.25f * (1.0f - t), center.y - r * 0.25f * (1.0f - t)}, r * (0.35f + 0.65f * t),
                                ImGui::ColorConvertFloat4ToU32({base.x * k, base.y * k, base.z * k, 1.0f}), 48);
        }
        break;
    }
    case AssetKind::Scene: ui::drawIcon(dl, icons::kCuboid, center, s * 0.46f, c.iconFolderScene.u32()); break;
    case AssetKind::Shader: {
        ImFont* mono = fonts().monoMedium;
        const float fs = s * 0.24f;
        const ImVec2 ts = ui::textSize(mono, fs, "Slang");
        ui::drawText(dl, mono, fs, {IM_ROUND(center.x - ts.x * 0.5f), IM_ROUND(center.y - ts.y * 0.5f)}, c.iconCpp.u32(),
                     "Slang");
        break;
    }
    }
}

} // namespace

AssetsPanel::AssetsPanel() : Panel("Assets", "Assets", icons::kFolder) {}

std::vector<HeaderAction> AssetsPanel::headerActions() const {
    return {{icons::kLayoutGrid, "Grid view", !m_listView}, {icons::kList, "List view", m_listView},
            {icons::kX, "Close panel"}};
}

void AssetsPanel::onHeaderAction(EditorContext&, int index) {
    if (index == 0) m_listView = false;
    if (index == 1) m_listView = true;
    if (index == 2) open = false;
}

void AssetsPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // --- Top row: breadcrumb, search, Import ---
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowH = m.fieldHeight;
        ImFont* f = fonts().regular;
        const float fs = m.fontUi + 0.5f;
        float x = p.x + 4.0f;
        const auto crumb = [&](const char* s, ImU32 col) {
            const ImVec2 ts = ui::textSize(f, fs, s);
            ui::drawText(dl, f, fs, {x, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)}, col, s);
            x += ts.x + 4.0f;
        };
        crumb("Assets", c.textMuted.u32());
        crumb("/", c.textFaint.u32());
        crumb(kFolders[static_cast<std::size_t>(m_folder)], c.textPrimary.u32());
        const float importW = 96.0f;
        const float searchX = x + 12.0f;
        const float searchW = (p.x + ImGui::GetContentRegionAvail().x) - searchX - importW - 12.0f;
        ImGui::SetCursorScreenPos({searchX, p.y});
        ui::searchField("##assetsearch", m_search, sizeof(m_search), "Search assets...", searchW, rowH);
        ImGui::SetCursorScreenPos({searchX + searchW + 12.0f, p.y});
        if (ui::secondaryButton("##import", icons::kUpload, "Import", {importW, rowH}))
            log::info("Asset import (cgltf + stb_image) arrives in M1");
        ImGui::SetCursorScreenPos({p.x, p.y + rowH + 10.0f});
    }

    // --- Folder column + tiles ---
    const float folderW = 150.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::BeginChild("##folders", {folderW, 0}, ImGuiChildFlags_None);
    for (int i = 0; i < static_cast<int>(kFolders.size()); ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float rh = m.rowHeight - 3.0f;
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##f", {w, rh})) m_folder = i;
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        ImDrawList* cdl = ImGui::GetWindowDrawList();
        if (m_folder == i) cdl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgSelected.u32(), m.radiusInput);
        else if (hovered) cdl->AddRectFilled(p, {p.x + w, p.y + rh}, c.bgHover.u32(), m.radiusInput);
        ui::drawIcon(cdl, icons::kFolder, {p.x + 16.0f, p.y + rh * 0.5f}, m.iconSize - 1.0f, c.iconFolder.u32());
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi + 0.5f, kFolders[static_cast<std::size_t>(i)]);
        ui::drawText(cdl, fonts().regular, m.fontUi + 0.5f, {p.x + 30.0f, IM_ROUND(p.y + (rh - ts.y) * 0.5f)},
                     m_folder == i ? c.textOnSelected.u32() : c.textPrimary.u32(), kFolders[static_cast<std::size_t>(i)]);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    {
        const ImVec2 p = ImGui::GetItemRectMax();
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        dl->AddLine({p.x + 6.0f, ImGui::GetItemRectMin().y - 6.0f}, {p.x + 6.0f, w->Pos.y + w->Size.y},
                    c.borderPanel.u32());
    }
    ImGui::SameLine(0.0f, 16.0f);

    ImGui::BeginChild("##tiles", {0, 0}, ImGuiChildFlags_None);
    const float tile = m.assetTile;
    const float tileH = tile + 36.0f;
    const float spacing = 10.0f;
    const float availW = ImGui::GetContentRegionAvail().x;
    const int perRow = std::max(1, static_cast<int>((availW + spacing) / (tile + spacing)));
    int shown = 0;
    ImDrawList* tdl = ImGui::GetWindowDrawList();
    for (int i = 0; i < static_cast<int>(kAssets.size()); ++i) {
        const AssetEntry& a = kAssets[static_cast<std::size_t>(i)];
        if (a.folder != m_folder && m_search[0] == 0) continue;
        if (!containsNoCase(a.name, m_search)) continue;
        if (shown % perRow != 0) ImGui::SameLine(0.0f, spacing);
        ++shown;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tile", {tile, tileH})) m_selected = i;
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool sel = m_selected == i;
        if (sel) tdl->AddRectFilled({p.x - 2.0f, p.y - 2.0f}, {p.x + tile + 2.0f, p.y + tileH}, c.bgSelected.u32(), m.radiusButton);
        else if (hovered) tdl->AddRectFilled({p.x - 2.0f, p.y - 2.0f}, {p.x + tile + 2.0f, p.y + tileH}, c.bgHover.u32(), m.radiusButton);
        const ImVec2 t0{p.x + 2.0f, p.y + 2.0f};
        const ImVec2 t1{p.x + tile - 2.0f, p.y + tile - 2.0f};
        tdl->AddRectFilled(t0, t1, c.bgRaised.u32(), m.radiusButton);
        tdl->AddRect(t0, t1, c.borderControl.u32(), m.radiusButton);
        drawThumbnail(tdl, a, t0, t1, ctx);
        if (sel) tdl->AddRect({p.x - 2.0f, p.y - 2.0f}, {p.x + tile + 2.0f, p.y + tileH}, c.accent.u32(), m.radiusButton, 2.0f);
        const ImVec2 ns = ui::textSize(fonts().regular, m.fontUi, a.name);
        ui::drawText(tdl, fonts().regular, m.fontUi, {IM_ROUND(p.x + (tile - ns.x) * 0.5f), p.y + tile + 4.0f},
                     sel ? c.textOnSelected.u32() : c.textPrimary.u32(), a.name);
        const ImVec2 ty = ui::textSize(fonts().medium, m.fontCaption - 1.0f, a.type);
        ui::drawText(tdl, fonts().medium, m.fontCaption - 1.0f, {IM_ROUND(p.x + (tile - ty.x) * 0.5f), p.y + tile + 20.0f},
                     c.textFaint.u32(), a.type);
    }
    if (shown == 0) ui::text("This folder is empty.", fonts().regular, m.fontUi, c.textMuted.u32());
    ImGui::EndChild();
}

} // namespace ayana::editor
