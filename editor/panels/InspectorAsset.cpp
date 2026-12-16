// The Inspector for an asset picked in the Assets panel: its import settings (D-205). A change is one undo step on the
// asset's .meta file, and the asset is imported again at once.

#include "InspectorFields.h"
#include "InspectorPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <array>
#include <format>

namespace ayana::editor {

using namespace inspector;

bool InspectorPanel::showsAsset(EditorContext& ctx) {
    // Whichever was picked last, the object or the asset.
    if (ctx.selectedAsset != m_lastAsset) {
        m_lastAsset = ctx.selectedAsset;
        const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(m_lastAsset) : nullptr;
        m_showAsset = a && (a->type == assets::AssetType::Texture || a->type == assets::AssetType::Model);
        m_scaleEdit = 0.0f;
    }
    if (ctx.selected != m_lastSelected) {
        m_lastSelected = ctx.selected;
        m_showAsset = false;
    }
    return m_showAsset && !m_locked;
}

void InspectorPanel::drawAsset(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const assets::AssetInfo* found = ctx.assets ? ctx.assets->find(m_lastAsset) : nullptr;
    if (!found) { // deleted or renamed
        m_showAsset = false;
        return;
    }
    const assets::AssetInfo asset = *found; // applying a change refreshes the database
    ImGui::PushID(asset.path.c_str());
    ui::text(asset.name + "." + asset.extension, fonts().semibold, m.fontUi + 1.0f, c.textPrimary.u32());
    ui::text(asset.path, fonts().regular, m.fontCaption, c.textMuted.u32());
    ImGui::Dummy({0.0f, 6.0f});
    sectionDivider();

    const auto apply = [&](const auto& settings, const char* what) {
        assets::ImportSettings raw = asset.settings;
        settings.store(raw);
        const std::string error = ctx.assetOps.writeText(asset.path + std::string(assets::kMetaExtension),
                                                         assets::metaText(asset.guid, raw), std::format("{} of {}", what, asset.name));
        if (!error.empty()) log::error("{}", error);
    };
    ImGui::BeginDisabled(!ctx.assetOps.writeText || ctx.playing); // undo is off during Play
    if (asset.type == assets::AssetType::Texture) {
        assets::TextureImport t = assets::TextureImport::from(asset.settings);
        int filter = t.smooth ? 1 : 0;
        if (choiceRow("Filter", filter, {"Pixelated", "Smooth"})) {
            t.smooth = filter == 1;
            apply(t, "Filter");
        }
        constexpr std::array<u32, 8> kSizes{0, 4096, 2048, 1024, 512, 256, 128, 64};
        const auto at = std::find(kSizes.begin(), kSizes.end(), t.maxSize);
        int size = at == kSizes.end() ? -1 : static_cast<int>(at - kSizes.begin()); // another value, set by hand: "?"
        if (choiceRow("Max size", size, {"No limit", "4096", "2048", "1024", "512", "256", "128", "64"})) {
            t.maxSize = kSizes[static_cast<usize>(size)];
            apply(t, "Max size");
        }
        if (const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(asset.path) : nullptr; tex && !tex->failed)
            readonlyRow("Size", nullptr, std::format("{} x {}", tex->width, tex->height).c_str());
    } else {
        assets::ModelImport model = assets::ModelImport::from(asset.settings);
        if (m_scaleEdit <= 0.0f) m_scaleEdit = model.scale;
        floatRow("Scale", m_scaleEdit, 0.01f, 0.0001f, 10000.0f, "%.4g", "Makes the model this many times as large");
        if (!ImGui::IsAnyItemActive() && m_scaleEdit != model.scale) { // once the drag or the typing is done
            model.scale = m_scaleEdit;
            apply(model, "Scale");
            m_scaleEdit = 0.0f;
        }
        if (const render::CachedModel* mesh = ctx.models ? ctx.models->get(asset.path) : nullptr; mesh && !mesh->failed) {
            const math::vec3 s = mesh->boundsMax - mesh->boundsMin;
            readonlyRow("Size", nullptr, std::format("{:.2f} x {:.2f} x {:.2f}", s.x, s.y, s.z).c_str());
            readonlyRow("Triangles", nullptr, std::to_string(mesh->triangles).c_str());
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

} // namespace ayana::editor
