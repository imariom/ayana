// The Inspector for an asset picked in the Assets panel: its import settings (D-205). A change is one undo step on the
// asset's .meta file, and the asset is imported again at once.

#include "InspectorFields.h"
#include "ShaderSettings.h"
#include "InspectorPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"

#include "ayana/assets/MapFile.h"
#include "ayana/assets/SpineFile.h"
#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace ayana::editor {

static constexpr const char* kCompressionTip = "On 3D materials: a quarter of the memory. Best takes longer to import. Sprites and small pictures aren't compressed";

using namespace inspector;

bool InspectorPanel::showsAsset(EditorContext& ctx) {
    // Whichever was picked last, the object or the asset.
    if (ctx.selectedAsset != m_lastAsset) {
        m_lastAsset = ctx.selectedAsset;
        const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(m_lastAsset) : nullptr;
        m_showAsset = a && a->type != assets::AssetType::Folder;
        m_scaleEdit = 0.0f;
        m_editingFrames = false;
        m_frame = 0;
    }
    if (ctx.selected != m_lastSelected) {
        m_lastSelected = ctx.selected;
        m_showAsset = false;
    }
    return m_showAsset && !m_locked;
}

bool InspectorPanel::drawFrames(const render::CachedTexture& texture,
                                std::vector<assets::SpriteFrame>& frames, const char*& what) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (!m_editingFrames) m_frameEdit = frames;
    const i32 width = static_cast<i32>(texture.width), height = static_cast<i32>(texture.height);
    bool done = false;
    ImGui::Dummy({0.0f, 6.0f});
    sectionDivider();
    ui::text("Sprite frames", fonts().semibold, m.fontUi, c.textPrimary.u32());
    if (m_frameEdit.empty())
        ui::text("None: the whole image, or a grid set on the Sprite Renderer.", fonts().regular, m.fontCaption, c.textMuted.u32());

    // The image with its frames; a click picks one.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float k = std::min(avail / static_cast<float>(width), 220.0f / static_cast<float>(height));
    const ImVec2 at = ImGui::GetCursorScreenPos(), size{static_cast<float>(width) * k, static_cast<float>(height) * k};
    ImGui::InvisibleButton("##frames", {std::max(size.x, 1.0f), std::max(size.y, 1.0f)});
    const bool clicked = ImGui::IsItemClicked();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, {at.x + size.x, at.y + size.y}, c.bgInput.u32());
    if (texture.preview) dl->AddImage(ui::texture(texture.preview), at, {at.x + size.x, at.y + size.y});
    const auto corner = [&](i32 x, i32 y) { return ImVec2{at.x + static_cast<float>(x) * k, at.y + static_cast<float>(y) * k}; };
    for (int i = 0; i < static_cast<int>(m_frameEdit.size()); ++i) {
        const assets::SpriteFrame& f = m_frameEdit[static_cast<usize>(i)];
        const ImVec2 a = corner(f.x, f.y), b = corner(f.x + f.width, f.y + f.height);
        if (clicked && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y) m_frame = i;
        dl->AddRect(a, b, c.gizmoCenter.withAlpha(0.6f).u32());
    }
    m_frame = std::clamp(m_frame, 0, std::max(0, static_cast<int>(m_frameEdit.size()) - 1));
    if (!m_frameEdit.empty()) {
        assets::SpriteFrame& f = m_frameEdit[static_cast<usize>(m_frame)];
        const ImVec2 a = corner(f.x, f.y), b = corner(f.x + f.width, f.y + f.height);
        dl->AddRect(a, b, c.uiSelection.u32(), 0.0f, 2.0f);
        dl->AddCircleFilled({a.x + (b.x - a.x) * f.pivot.x, b.y - (b.y - a.y) * f.pivot.y}, 3.5f, c.uiSelection.u32());
        ImGui::Dummy({0.0f, 4.0f});
        readonlyRow("Frame", nullptr, std::format("{} of 0-{}{}", m_frame, m_frameEdit.size() - 1, f.name.empty() ? "" : "  " + f.name).c_str());
        const auto whole = [](float v, i32 lo, i32 hi) { return std::clamp(static_cast<i32>(std::lround(std::clamp(v, 0.0f, 1.0e6f))), lo, std::max(lo, hi)); };
        math::vec2 pos{static_cast<float>(f.x), static_cast<float>(f.y)};
        if (vectorRow("Position", &pos.x, 2, 1.0f, "%.0f", "In pixels, from the image's top left corner")) {
            f.x = whole(pos.x, 0, width - f.width);
            f.y = whole(pos.y, 0, height - f.height);
            m_editingFrames = true;
        }
        math::vec2 extent{static_cast<float>(f.width), static_cast<float>(f.height)};
        if (vectorRow("Frame size", &extent.x, 2, 1.0f, "%.0f", "Width and height in pixels")) {
            f.width = whole(extent.x, 1, width - f.x);
            f.height = whole(extent.y, 1, height - f.y);
            m_editingFrames = true;
        }
        if (vectorRow("Pivot", &f.pivot.x, 2, 0.01f, "%.2f",
                      "The point placed at the object, and turned around: 0, 0 is the bottom left, 0.5, 0 the feet"))
            m_editingFrames = true;
        if (m_editingFrames && !ImGui::IsAnyItemActive()) { // once the drag or the typing is done
            what = "Sprite frame";
            done = m_frameEdit != frames;
            m_editingFrames = false;
        }
    }
    ImGui::Dummy({0.0f, 4.0f});
    if (m_openSlicer && ui::secondaryButton("##slicer", icons::kGrid, "Open Sprite Slicer", {avail, m.inputHeight})) m_openSlicer();
    const float half = (avail - 8.0f) * 0.5f;
    if (ui::secondaryButton("##addFrame", icons::kPlus, "Add Frame", {half, m.inputHeight})) {
        // As large as the one shown, to its right when there's room.
        assets::SpriteFrame f{.width = width, .height = height};
        if (!m_frameEdit.empty()) {
            f = m_frameEdit[static_cast<usize>(m_frame)];
            f.name.clear();
            if (f.x + f.width * 2 <= width) f.x += f.width;
        }
        m_frameEdit.push_back(std::move(f));
        m_frame = static_cast<int>(m_frameEdit.size()) - 1;
        what = "Add sprite frame";
        done = true;
    }
    ui::debugRect("add-frame");
    ImGui::SameLine(0.0f, 8.0f);
    if (ui::secondaryButton("##removeFrame", icons::kTrash, "Remove", {half, m.inputHeight}, m_frameEdit.empty())) {
        m_frameEdit.erase(m_frameEdit.begin() + m_frame);
        what = "Remove sprite frame";
        done = true;
    }
    if (done) {
        frames = m_frameEdit;
        m_editingFrames = false;
    }
    return done;
}

void InspectorPanel::finishMaterial(EditorContext& ctx) {
    if (m_materialPath.empty() || ImGui::IsAnyItemActive()) return;
    const std::string path = std::exchange(m_materialPath, std::string());
    if (!ctx.materials || !ctx.assets || !ctx.assets->find(path)) return; // deleted, or the project was closed
    const std::string name = path.substr(path.find_last_of('/') + 1);
    const std::string error = ctx.assetOps.writeText(path, render::writeMaterial(m_materialEdit, ctx.assets),
                                                     std::format("{} of {}", m_materialChange, name.substr(0, name.find_last_of('.'))));
    if (!error.empty()) log::error("{}", error);
    ctx.materials->preview(path, nullptr); // back to the file, which says the same
}

namespace {
void wrappedText(const std::string& text, const Color& color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color.vec4());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}
} // namespace

void InspectorPanel::drawMaterial(EditorContext& ctx, const std::string& path) {
    const render::GpuMaterial* material = ctx.materials ? ctx.materials->get(path) : nullptr;
    const reflect::TypeInfo* type = reflect::registry().get<render::MaterialAsset>();
    if (!material || !type) return;
    render::MaterialAsset edited = material->asset;
    // Settings that do nothing as things are aren't shown.
    const FieldFilter filter = [](const reflect::FieldInfo& f, const void* object) {
        const auto& m = *static_cast<const render::MaterialAsset*>(object);
        if (f.name == "opacity") return m.blend != render::MaterialBlend::Opaque;
        if (f.name == "cutoff") return m.blend == render::MaterialBlend::Cutout;
        if (!m.shader.empty() && (f.name == "clearCoat" || f.name == "sheen" || f.name == "lightThrough" || f.name == "rainDrops")) return false; // its shader lights it
        if (f.name == "coatRoughness") return m.shader.empty() && m.clearCoat > 0.0f;
        if (f.name == "sheenRoughness") return m.shader.empty() && math::dot(m.sheen, m.sheen) > 0.0f;
        if (f.name == "throughColor" || f.name == "throughDepth") return m.shader.empty() && m.lightThrough > 0.0f;
        if (f.name == "normalStrength") return !m.normalTexture.empty();
        if (f.name == "occlusionStrength") return !m.occlusionTexture.empty();
        if (f.name == "tiling")
            return !m.occlusionTexture.empty() || !m.baseColorTexture.empty() || !m.metallicRoughnessTexture.empty() || !m.normalTexture.empty() || !m.emissiveTexture.empty();
        return true;
    };
    bool changed = drawFields(ctx, *type, &edited, filter, [this](const reflect::FieldInfo& f) { m_materialChange = f.displayName; });
    // Its shader's settings (D-354): what the material says, else what the shader does.
    if (const render::ShaderAsset* shader = ctx.materials->shaders.asset(edited.shader)) {
        ImGui::Dummy({0.0f, 6.0f});
        sectionDivider();
        ui::text(edited.shader.substr(edited.shader.find_last_of('/') + 1), fonts().semibold, metrics().fontUi, colors().textPrimary.u32());
        if (const std::string& wrong = ctx.materials->shaders.errors(edited.shader); !wrong.empty()) wrappedText(wrong, colors().statusError);
        shaderSettingRows(ctx, *shader,
                          {.value = [&](const render::ShaderSetting& s) {
                               const auto at = std::ranges::find(edited.settings, s.name, &render::MaterialSetting::name);
                               return at == edited.settings.end() ? render::MaterialSetting{s.name, s.value, {}} : *at;
                           },
                           .set = [&](render::MaterialSetting to, const std::string& label) {
                               const auto at = std::ranges::find(edited.settings, to.name, &render::MaterialSetting::name);
                               if (at == edited.settings.end()) edited.settings.push_back(std::move(to));
                               else *at = std::move(to);
                               m_materialChange = label;
                               changed = true;
                           },
                           .own = {}});
    }
    if (changed) {
        m_materialPath = path;
        m_materialEdit = edited;
        ctx.materials->preview(path, &edited);
    }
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
    ui::text(asset.name + "." + asset.extension, fonts().semibold, m.fontTitle, c.textPrimary.u32());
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
        int quality = static_cast<int>(t.quality);
        if (choiceRow("Compression", quality, {"Normal", "Fast", "Best", "None"}, kCompressionTip)) {
            t.quality = static_cast<assets::TextureQuality>(quality);
            apply(t, "Compression");
        }
        int kind = t.normalMap ? 1 : 0;
        if (choiceRow("Holds", kind, {"Colors", "Normal map"},
                      "Normal map: which way each pixel faces, for a Sprite Renderer's Normal Map and 2D light. Read as it is, not as colors")) {
            t.normalMap = kind == 1;
            apply(t, "Texture kind");
        }
        if (const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(asset.path) : nullptr; tex && !tex->failed) {
            readonlyRow("Size", nullptr, std::format("{} x {}", tex->width, tex->height).c_str());
            const char* what = "Sprite frames";
            m_openSlicer = ctx.openSlicer;
            if (drawFrames(*tex, t.frames, what)) apply(t, what);
        }
    } else if (asset.type == assets::AssetType::Material) {
        drawMaterial(ctx, asset.path);
    } else if (asset.type != assets::AssetType::Model) {
        ImGui::EndDisabled(); // it only shows and opens
        drawAssetInfo(ctx, asset);
        if (asset.extension == "shader" && ctx.materials) { // the project's own (D-354)
            const render::ShaderAsset* shader = ctx.materials->shaders.asset(asset.path);
            const std::string& wrong = ctx.materials->shaders.errors(asset.path);
            if (shader) readonlyRow("Draws", nullptr, shader->sprite && shader->mesh ? "Sprites and meshes" : shader->sprite ? "Sprites" : "Meshes");
            if (shader) readonlyRow("Settings", nullptr, std::to_string(shader->settings.size()).c_str());
            if (!wrong.empty()) wrappedText(wrong, colors().statusError);
            if (ui::secondaryButton("##newMaterial", icons::kPaintBucket, "New Material With It", {ImGui::GetContentRegionAvail().x, m.inputHeight}, !ctx.assetOps.newMaterial || ctx.playing)) {
                render::MaterialAsset made;
                made.shader = asset.path;
                const usize slash = asset.path.find_last_of('/');
                if (const std::string path = ctx.assetOps.newMaterial(slash == std::string::npos ? std::string() : asset.path.substr(0, slash), made); !path.empty()) ctx.selectedAsset = path;
            }
            ui::debugRect("shader-material");
        }
        ImGui::BeginDisabled(!ctx.assetOps.writeText || ctx.playing);
        if (asset.type == assets::AssetType::Prefab && asset.extension == "json") { // D-378
            assets::SpineImport spine = assets::SpineImport::from(asset.settings);
            if (m_scaleEdit <= 0.0f || !ImGui::IsAnyItemActive()) m_scaleEdit = spine.pixelsPerUnit;
            floatRow("Pixels/Unit", m_scaleEdit, 0.5f, 0.01f, 4096.0f, "%.4g", "Spine's units, which are its pictures' pixels, in a unit of the world");
            if (ImGui::IsItemDeactivatedAfterEdit() && m_scaleEdit != spine.pixelsPerUnit && m_scaleEdit > 0.0f) {
                spine.pixelsPerUnit = m_scaleEdit;
                apply(spine, "Pixels per unit");
            }
        }
        if (assets::isMapFile(asset.extension)) { // how it's brought in (D-376)
            assets::MapImport map = assets::MapImport::from(asset.settings);
            if (textRow("Solid", map.solid, "Names of layers that the player can't walk through, separated by commas. For LDtk, names of IntGrid values too")) apply(map, "Solid layers");
            ui::debugRect("asset.solid");
            if (m_scaleEdit < 0.0f || !ImGui::IsAnyItemActive()) m_scaleEdit = map.pixelsPerUnit;
            floatRow("Pixels/Unit", m_scaleEdit, 0.5f, 0.0f, 4096.0f, "%.4g", "Pixels of the map in a unit of the world. 0: a tile is a unit");
            if (ImGui::IsItemDeactivatedAfterEdit() && m_scaleEdit != map.pixelsPerUnit) {
                map.pixelsPerUnit = m_scaleEdit;
                apply(map, "Pixels per unit");
            }
        }
    } else {
        assets::ModelImport model = assets::ModelImport::from(asset.settings);
        if (m_scaleEdit <= 0.0f) m_scaleEdit = model.scale;
        floatRow("Scale", m_scaleEdit, 0.01f, 0.0001f, 10000.0f, "%.4g", "Makes the model this many times as large");
        if (!ImGui::IsAnyItemActive() && m_scaleEdit != model.scale) { // once the drag or the typing is done
            model.scale = m_scaleEdit;
            apply(model, "Scale");
            m_scaleEdit = 0.0f;
        }
        int levels = model.levels ? 0 : 1;
        if (choiceRow("Detail", levels, {"By distance", "Always full"}, "Simpler versions for a distance, made at import, where the difference is less than half a pixel")) {
            model.levels = levels == 0;
            apply(model, "Detail levels");
        }
        int clusters = model.clusters ? 1 : 0;
        if (choiceRow("Geometry", clusters, {"Ordinary", "Virtual"},
                      "Virtual: for models of a hundred thousand triangles and more. It's cut into clusters, each drawn at the detail its pixels need and read from the disk when it comes near")) {
            model.clusters = clusters == 1;
            apply(model, "Virtual geometry");
        }
        int quality = static_cast<int>(model.textures);
        if (choiceRow("Textures", quality, {"Normal", "Fast", "Best", "None"}, kCompressionTip)) {
            model.textures = static_cast<assets::TextureQuality>(quality);
            apply(model, "Texture compression");
        }
        if (const render::CachedModel* mesh = ctx.models ? ctx.models->get(asset.path) : nullptr; mesh && !mesh->failed) {
            const math::vec3 s = mesh->boundsMax - mesh->boundsMin;
            readonlyRow("Size", nullptr, std::format("{:.2f} x {:.2f} x {:.2f}", s.x, s.y, s.z).c_str());
            if (mesh->virtualTriangles) readonlyRow("Virtual triangles", nullptr, std::to_string(mesh->virtualTriangles).c_str());
            readonlyRow("Triangles", nullptr, std::to_string(mesh->triangles).c_str());
            readonlyRow("Detail levels", nullptr, mesh->levels ? std::format("{} simpler", mesh->levels).c_str() : "None");
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

} // namespace ayana::editor
