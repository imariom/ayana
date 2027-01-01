#include "TerrainEdit.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"
#include "InspectorFields.h"
#include "SceneGeometry.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/render/TerrainCache.h>
#include <ayana/scene/Terrain3D.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>

namespace ayana::editor {

using assets::TerrainBrush;
using assets::TerrainData;
using namespace inspector;
using Tool = EditorContext::GroundTool::Kind;

namespace {

constexpr const char* toolName(Tool t) {
    return t == Tool::Raise ? "Raise Ground" : t == Tool::Smooth ? "Smooth Ground" : t == Tool::Flatten ? "Flatten Ground" : t == Tool::Plant ? "Grow Plants" : t == Tool::Hole ? "Cut Hole" : t == Tool::Cave ? "Dig Cave" : "Paint Ground";
}

// Writes the ground to its file, as a named step.
void save(EditorContext& ctx, const std::string& path, std::string before, const TerrainData& now, const std::string& name) {
    const std::filesystem::path file = ctx.assets->absolutePath(path);
    std::string after = assets::writeTerrain(now);
    if (after == before) return;
    std::ofstream out(file, std::ios::binary);
    out.write(after.data(), static_cast<std::streamsize>(after.size()));
    out.close();
    if (!out) {
        log::error("Couldn't write {}", path);
        return;
    }
    ctx.commands->beginStep(name);
    ctx.commands->recordWrite(file, std::move(before), std::move(after));
    ctx.commands->endStep();
    if (ctx.assetOps.refresh) ctx.assetOps.refresh();
}

// All of a ground changed at once.
void replace(EditorContext& ctx, const std::string& path, const TerrainData& now, const std::string& name) {
    save(ctx, path, readTextFile(ctx.assets->absolutePath(path)).value_or(std::string()), now, name);
}

} // namespace

bool handleGroundTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    EditorContext::GroundTool& tool = ctx.ground;
    const scene::Terrain3D* t = !ctx.is2D() && ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::Terrain3D>(ctx.selected) : nullptr;
    render::TerrainCache* cache = ctx.materials ? ctx.materials->terrains.get() : nullptr;
    const auto end = [&] {
        if (tool.stroke.empty()) return;
        const std::string path = std::exchange(tool.stroke, {});
        if (const auto ground = cache ? cache->data(path) : nullptr) save(ctx, path, std::move(tool.before), *ground, toolName(tool.kind));
        tool.before.clear();
    };
    if (!t || !cache || ctx.playing || tool.kind == Tool::None || (!tool.stroke.empty() && tool.stroke != t->asset)) {
        end();
        if (!t || ctx.playing) tool.kind = Tool::None;
        return false;
    }
    const scene::Foliage* foliage = ctx.scene->get<scene::Foliage>(ctx.selected);
    if (tool.kind == Tool::Plant && !foliage) {
        end();
        tool.kind = Tool::None;
        return false;
    }
    const bool held = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!held) end();
    const std::shared_ptr<TerrainData> ground = cache->data(t->asset);
    if (!ground || (!ctx.viewportHovered && tool.stroke.empty())) return false;
    const ViewInfo v = makeView(ctx, min, max);
    const Ray ray = mouseRay(ctx, v, ImGui::GetIO().MousePos);
    const math::mat4 world = ctx.scene->worldMatrix(ctx.selected);
    const std::optional<float> hit = scene::hitGround(world, *t, *ground, ray.origin, ray.dir, nullptr);
    if (!hit) return held;
    const math::vec3 at = ray.origin + ray.dir * *hit;

    // The brush's circle, lying on the ground.
    const bool lower = (tool.kind == Tool::Raise || tool.kind == Tool::Plant || tool.kind == Tool::Hole || tool.kind == Tool::Cave) && ImGui::GetIO().KeyAlt;
    const ThemeColors& c = colors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const math::vec3 side = math::normalize(math::cross(ray.dir, std::abs(ray.dir.y) > 0.9f ? math::vec3{1, 0, 0} : math::vec3{0, 1, 0}));
    const auto ring = [&](float radius, ImU32 ink, float width) {
        ImVec2 last{};
        bool was = false;
        for (int k = 0; k <= 64; ++k) {
            const float a = static_cast<float>(k) / 64.0f * math::kTwoPi;
            std::optional<math::vec3> p;
            if (tool.kind == Tool::Cave) p = at + (side * std::cos(a) + math::cross(side, ray.dir) * std::sin(a)) * radius; // a ball, which looks round from everywhere
            else p = scene::groundAt(world, *t, *ground, at + math::vec3{std::cos(a), 0.0f, std::sin(a)} * radius);
            ImVec2 s;
            const bool is = p && v.toScreen(*p, s);
            if (is && was) dl->AddLine(last, s, ink, width);
            last = s, was = is;
        }
    };
    ring(tool.size, (lower ? c.statusError : c.accent).u32(), 2.0f);
    if (tool.kind != Tool::Hole && tool.kind != Tool::Cave) ring(tool.size * 0.3f, (lower ? c.statusError : c.accent).u32(), 1.0f); // where it's strongest
    dl->PopClipRect();

    if (!held) return false;
    const math::vec2 place = scene::placeOn(world, *t, at).value_or(math::vec2{0.5f, 0.5f});
    if (tool.stroke.empty()) {
        if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return false; // pressed somewhere else
        tool.stroke = t->asset;
        tool.before = readTextFile(ctx.assets->absolutePath(t->asset)).value_or(std::string());
        tool.goal = ground->heightAt(place);
        tool.since = 1.0f;
        tool.reach = 0.0f;
    }
    // How much it does goes by time, so it's the same however fast the editor draws.
    const float seconds = std::min(ImGui::GetIO().DeltaTime, 0.1f), strength = std::clamp(tool.strength, 0.01f, 1.0f);
    const render::TerrainShape shape = scene::terrainShape(*t);
    const float scale = std::max(math::length(world.cols[0].xyz()), 1e-4f);
    using What = render::TerrainCache::What;
    if (tool.kind == Tool::Cave) { // a ball at a time, each a little further in than the last
        constexpr float kEvery = 0.04f;
        if (tool.since += seconds; tool.since < kEvery) return true;
        const float passed = std::min(tool.since, 0.1f), squares = static_cast<float>(ground->points() - 1) / (shape.size.x * scale);
        tool.since = 0.0f;
        const float step = std::max(strength * 4.0f * tool.size * passed, 0.15f / squares);
        // On a steep hill a thin slice can fall between the ground's points, and nothing moves. So the next ball goes further in, until something does.
        const bool stuck = tool.reach > 0.0f && math::length(at - tool.face) < step * 0.25f;
        const float deep = tool.reach = std::min(stuck ? tool.reach + step : step, tool.size);
        tool.face = at;
        const math::vec3 middle = math::transformPoint(math::inverse(world), at + ray.dir * (deep - tool.size) * (lower ? -1.0f : 1.0f));
        const assets::TerrainDig ball{.place = {middle.x / shape.size.x + 0.5f, (middle.y - shape.lowest) / shape.size.y, middle.z / shape.size.z + 0.5f}, .radius = tool.size * squares, .rough = lower ? 0.0f : tool.rough, .fill = lower};
        cache->changed(t->asset, assets::dig(*ground, ball, shape.size.y / shape.size.x), What::Heights);
        return true;
    }
    TerrainBrush b{.place = place, .radius = tool.size / (shape.size.x * scale), .stretch = shape.size.x / shape.size.z, .goal = tool.goal, .layer = static_cast<u32>(std::max(tool.layer, 0))};
    using Kind = TerrainBrush::Kind;
    switch (tool.kind) {
    case Tool::Raise: // a wide brush makes a hill in the time a small one makes a mound
        b.kind = lower ? Kind::Lower : Kind::Raise;
        b.amount = strength * tool.size * 1.2f * seconds / (shape.size.y * scale);
        break;
    case Tool::Smooth: b.kind = Kind::Smooth, b.amount = 1.0f - std::exp(-strength * 30.0f * seconds); break;
    case Tool::Flatten: b.kind = Kind::Flatten, b.amount = 1.0f - std::exp(-strength * 10.0f * seconds); break;
    case Tool::Plant: {
        const usize count = std::min(foliage->kinds.size(), assets::kPlantKinds);
        if (count == 0) return true;
        b.kind = lower ? Kind::Clear : Kind::Plant, b.amount = 1.0f - std::exp(-strength * 14.0f * seconds);
        b.layer = static_cast<u32>(std::clamp(tool.plant, 0, static_cast<i32>(count) - 1));
        break;
    }
    case Tool::Hole: b.kind = lower ? Kind::Close : Kind::Hole, b.amount = 1.0f; break;
    default: b.kind = Kind::Paint, b.amount = 1.0f - std::exp(-strength * 14.0f * seconds); break;
    }
    const assets::TerrainArea changed = assets::dab(*ground, b);
    cache->changed(t->asset, changed, b.kind == Kind::Paint ? What::Layers : b.kind == Kind::Plant || b.kind == Kind::Clear ? What::Plants : What::Heights);
    return true;
}

void drawTerrainExtras(EditorContext& ctx, scene::EntityId id, const scene::Terrain3D& t) {
    if (ctx.playing || !ctx.assets) return;
    const ThemeMetrics& m = metrics();
    EditorContext::GroundTool& tool = ctx.ground;
    const std::shared_ptr<TerrainData> ground = ctx.materials ? ctx.materials->terrains->data(t.asset) : nullptr;
    if (!ground) {
        propertyLabel("Shape");
        if (ui::secondaryButton("##ground-new", icons::kPlus, "New Ground", {0.0f, m.inputHeight}, !ctx.assetOps.newTerrain)) {
            ctx.commands->beginStep("New Ground");
            if (const std::string path = ctx.assetOps.newTerrain(""); !path.empty())
                if (scene::Terrain3D* mine = ctx.scene->get<scene::Terrain3D>(id)) mine->asset = path;
            ctx.commands->endStep();
        }
        ui::debugRect("ground.new");
        return;
    }
    propertyLabel("Brush");
    const auto pick = [&](const char* name, const char* icon, const char* tip, Tool which) {
        const bool on = tool.kind == which && ctx.selected == id;
        if (ui::iconButton(name, icon, m.inputHeight, tip, on, true)) {
            tool.kind = on ? Tool::None : which;
            ctx.scatterPaint = false;
        }
        ui::debugRect(std::string("ground.") + (name + 2));
        ImGui::SameLine(0.0f, 4.0f);
    };
    pick("##raise", icons::kMountain, "Raise: drag in the Scene view (Alt lowers)", Tool::Raise);
    pick("##smooth", icons::kWaves, "Smooth", Tool::Smooth);
    pick("##flatten", icons::kMinus, "Flatten to the height where you start", Tool::Flatten);
    pick("##paint", icons::kPaintbrush, "Paint a layer", Tool::Paint);
    pick("##hole", icons::kCircleDashed, "Hole: cut the ground away (Alt closes it)", Tool::Hole);
    pick("##cave", icons::kPickaxe, "Cave: dig where you look (Alt fills it). Hold, and it goes on into the hill", Tool::Cave);
    ImGui::NewLine();
    if (tool.kind != Tool::None && tool.kind != Tool::Plant) {
        if (tool.kind == Tool::Paint) {
            const usize count = std::min(t.layers.size(), TerrainData::kLayers);
            const auto name = [&](usize i) { return t.layers[i].name.empty() ? std::format("Layer {}", i + 1) : t.layers[i].name; };
            tool.layer = std::clamp(tool.layer, 0, std::max(0, static_cast<i32>(count) - 1));
            propertyLabel("Paint With");
            ImGui::SetNextItemWidth(-1.0f);
            if (ui::beginCombo("##ground-layer", count ? name(static_cast<usize>(tool.layer)).c_str() : "No layers")) {
                for (usize i = 0; i < count; ++i)
                    if (ui::comboItem(std::format("{}##{}", name(i), i).c_str(), static_cast<usize>(tool.layer) == i)) tool.layer = static_cast<i32>(i);
                ui::endCombo();
            }
            ui::debugRect("ground.layer");
        }
        floatRow("Brush Size", tool.size, 0.1f, 0.5f, 100.0f, "%.1f", "Its radius, in units");
        if (tool.kind != Tool::Hole) floatRow("Strength", tool.strength, 0.01f, 0.01f, 1.0f, "%.2f");
        if (tool.kind == Tool::Cave) floatRow("Uneven", tool.rough, 0.01f, 0.0f, 1.0f, "%.2f", "How rough the walls are. 0: smooth");
    }
    propertyLabel("Make");
    const float half = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ui::secondaryButton("##ground-hills", icons::kMountain, "Hills", {half, m.inputHeight})) ImGui::OpenPopup("##hills");
    ui::debugRect("ground.hills");
    ImGui::SameLine(0.0f, 4.0f);
    if (ui::secondaryButton("##ground-picture", icons::kImage, "Picture", {half, m.inputHeight})) ImGui::OpenPopup("##heightmap");
    const render::TerrainShape shape = scene::terrainShape(t);
    if (ui::beginPopup("##hills", 300.0f)) {
        assets::TerrainHills& h = tool.hills;
        int seed = static_cast<int>(h.seed);
        propertyLabel("Seed");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragInt("##seed", &seed, 0.1f, 1, 100000)) h.seed = static_cast<u32>(std::max(seed, 1));
        floatRow("Hill Size", h.size, 0.01f, 0.05f, 1.0f, "%.2f", "Of the largest hills, as a part of the ground's side");
        floatRow("Height", h.height, 0.01f, 0.0f, 1.0f, "%.2f", "From the lowest place to the highest, as a part of what's possible");
        floatRow("Lowest", h.floor, 0.01f, 0.0f, 1.0f, "%.2f", "Where the lowest place is, as a part of what's possible");
        floatRow("Roughness", h.rough, 0.01f, 0.0f, 1.0f, "%.2f");
        floatRow("Ridges", h.ridges, 0.01f, 0.0f, 1.0f, "%.2f", "0: round hills. 1: sharp mountains");
        propertyLabel("Paint by Shape", "Grass on the flat, rock on slopes, snow on the heights and sand low down: the first four layers in that order");
        ui::checkboxField("##by-shape", tool.byShape);
        ImGui::Dummy({0.0f, 4.0f});
        if (ui::primaryButton("##make-hills", icons::kMountain, "Make Hills", {-1.0f, 0.0f})) {
            TerrainData now = *ground;
            assets::makeHills(now, h);
            if (tool.byShape) assets::layersByShape(now, shape.size.y / std::max(std::min(shape.size.x, shape.size.z), 0.01f));
            replace(ctx, t.asset, now, "Make Hills");
        }
        ui::debugRect("ground.make-hills");
        ui::endPopup();
    }
    if (ui::beginPopup("##heightmap", 300.0f)) {
        std::string picture;
        if (assetField(ctx, "Height Map", picture, assets::AssetType::Texture, "White is the highest, black the lowest. A PNG with 16 bits a color is best: with 8, slopes have steps") && !picture.empty()) {
            TerrainData now = *ground;
            if (assets::heightsFromPicture(now, readTextFile(ctx.assets->absolutePath(picture)).value_or(std::string()))) replace(ctx, t.asset, now, "Heights from Picture");
            else log::error("{} can't be used as a height map", picture);
            ImGui::CloseCurrentPopup();
        }
        ui::endPopup();
    }
    propertyLabel("Points", "How many heights along each side: more for smaller detail. A change keeps the shape");
    ImGui::SetNextItemWidth(-1.0f);
    const auto points = [&](u32 chunks) {
        const u32 n = chunks * TerrainData::kChunk;
        return std::format("{} · {:.2f} units apart", n + 1, shape.size.x / static_cast<float>(n));
    };
    if (ui::beginCombo("##ground-points", points(ground->chunks).c_str())) {
        for (u32 chunks = 1; chunks <= TerrainData::kMost; chunks *= 2)
            if (ui::comboItem(points(chunks).c_str(), chunks == ground->chunks) && chunks != ground->chunks) replace(ctx, t.asset, assets::resized(*ground, chunks), "Change Points");
        ui::endCombo();
    }
    ui::debugRect("ground.points");
}

void drawFoliageExtras(EditorContext& ctx, scene::EntityId id, const scene::Foliage& f) {
    if (ctx.playing || !ctx.assets) return;
    const ThemeMetrics& m = metrics();
    EditorContext::GroundTool& tool = ctx.ground;
    const scene::Terrain3D* t = ctx.scene->get<scene::Terrain3D>(id);
    const std::shared_ptr<TerrainData> ground = t && ctx.materials ? ctx.materials->terrains->data(t->asset) : nullptr;
    if (!ground) {
        ui::text("It grows on a Terrain: add one to this object.", fonts().regular, m.fontCaption, colors().textMuted.u32());
        return;
    }
    const bool on = tool.kind == Tool::Plant && ctx.selected == id;
    propertyLabel("Brush");
    if (ui::iconButton("##plant", icons::kSprout, m.inputHeight, "Grow plants: drag in the Scene view (Alt clears them)", on, true)) {
        tool.kind = on ? Tool::None : Tool::Plant;
        ctx.scatterPaint = false;
    }
    ui::debugRect("foliage.plant");
    if (on) {
        const usize count = std::min(f.kinds.size(), assets::kPlantKinds);
        const auto name = [&](usize i) { return f.kinds[i].name.empty() ? std::format("Kind {}", i + 1) : f.kinds[i].name; };
        tool.plant = std::clamp(tool.plant, 0, std::max(0, static_cast<i32>(count) - 1));
        propertyLabel("Paint With");
        ImGui::SetNextItemWidth(-1.0f);
        if (ui::beginCombo("##foliage-kind", count ? name(static_cast<usize>(tool.plant)).c_str() : "No kinds")) {
            for (usize i = 0; i < count; ++i)
                if (ui::comboItem(std::format("{}##{}", name(i), i).c_str(), static_cast<usize>(tool.plant) == i)) tool.plant = static_cast<i32>(i);
            ui::endCombo();
        }
        floatRow("Brush Size", tool.size, 0.1f, 0.5f, 100.0f, "%.1f", "Its radius, in units");
        floatRow("Strength", tool.strength, 0.01f, 0.01f, 1.0f, "%.2f");
    }
    propertyLabel("Painting", "What the brush grew and cleared. Without it, plants grow only where their rules say");
    if (ui::secondaryButton("##foliage-reset", icons::kEraser, "Clear Painting", {0.0f, m.inputHeight}, ground->plants.empty())) {
        TerrainData now = *ground;
        now.plants.clear();
        replace(ctx, t->asset, now, "Clear Painting");
    }
    ui::debugRect("foliage.reset");
}

} // namespace ayana::editor
