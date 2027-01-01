#include "ShaderSettings.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"
#include "InspectorFields.h"

#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>

#include <algorithm>
#include <cctype>

namespace ayana::editor::inspector {

namespace {
// "edge_width" as "Edge Width".
std::string labelOf(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == '_') {
            out += ' ';
            start = true;
            continue;
        }
        out += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
        start = false;
    }
    return out;
}
} // namespace

void shaderSettingRows(EditorContext& ctx, const render::ShaderAsset& shader, const ShaderSettingRows& rows) {
    for (const render::ShaderSetting& s : shader.settings) {
        using Kind = render::ShaderSetting::Kind;
        if (s.kind == Kind::Texture && !rows.textures) continue;
        render::MaterialSetting value = rows.value(s);
        const std::string label = labelOf(s.name);
        bool set = false;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (rows.own && rows.own(s)) // an accent bar, as a prefab's changed fields have
            ImGui::GetWindowDrawList()->AddRectFilled({p.x - 6.0f, p.y + 4.0f}, {p.x - 4.0f, p.y + metrics().inputHeight - 4.0f}, colors().accent.u32(), 1.0f);
        ImGui::PushID(s.name.c_str());
        switch (s.kind) {
        case Kind::Number: {
            const bool limits = s.max > s.min;
            set = floatRow(label.c_str(), value.value.x, limits ? (s.max - s.min) / 200.0f : 0.01f, limits ? s.min : -1.0e6f, limits ? s.max : 1.0e6f, "%.3g", s.hint);
            break;
        }
        case Kind::Vector: set = vectorRow(label.c_str(), &value.value.x, 4, 0.01f, "%.3g", s.hint); break;
        case Kind::Color: {
            math::vec3 color = value.value.xyz();
            set = colorRow(label.c_str(), color);
            value.value = {color.x, color.y, color.z, 1.0f};
            break;
        }
        case Kind::Toggle: {
            int on = value.value.x > 0.5f ? 1 : 0;
            set = choiceRow(label.c_str(), on, {"Off", "On"}, s.hint.empty() ? nullptr : s.hint.c_str());
            value.value = {static_cast<float>(on), 0, 0, 0};
            break;
        }
        case Kind::Texture: set = assetField(ctx, label.c_str(), value.texture, assets::AssetType::Texture, s.hint); break;
        }
        ImGui::PopID();
        ui::debugRect("setting." + s.name, p, {p.x + ImGui::GetContentRegionAvail().x, p.y + metrics().inputHeight});
        if (set) rows.set(std::move(value), label);
    }
}

const render::GpuMaterial* shadedMaterial(EditorContext& ctx, scene::EntityId id) {
    if (!ctx.materials) return nullptr;
    const auto of = [&](const std::string& path, render::ShaderUse use) -> const render::GpuMaterial* {
        const render::GpuMaterial* m = path.empty() ? nullptr : ctx.materials->get(path);
        return m && m->shaderFor(use) && !m->shader->asset.settings.empty() ? m : nullptr;
    };
    if (const scene::SpriteRenderer* s = ctx.scene->get<scene::SpriteRenderer>(id))
        if (const render::GpuMaterial* m = of(s->material, render::ShaderUse::Sprite)) return m;
    if (const scene::MeshRenderer* s = ctx.scene->get<scene::MeshRenderer>(id)) return of(s->materialAsset, render::ShaderUse::Mesh);
    return nullptr;
}

void ownSettingsButton(EditorContext& ctx, scene::EntityId id) {
    if (!shadedMaterial(ctx, id) || ctx.scene->has<scene::MaterialValues>(id)) return;
    if (ui::secondaryButton("##ownSettings", icons::kSlidersHorizontal, "Change Its Settings Here", {ImGui::GetContentRegionAvail().x, metrics().inputHeight})) {
        ctx.scene->set(id, scene::MaterialValues{});
        ctx.commands->markEdit("Add Material Values");
    }
    ui::debugRect("own-settings");
}

bool drawMaterialValues(EditorContext& ctx, scene::EntityId id, scene::MaterialValues& values) {
    const render::GpuMaterial* material = shadedMaterial(ctx, id);
    if (!material) return false;
    const auto own = [&](const std::string& name) { return std::ranges::find(values.values, name, &scene::MaterialValue::name); };
    bool changed = false;
    const ShaderSettingRows rows{
        .value = [&](const render::ShaderSetting& s) {
            if (const auto o = own(s.name); o != values.values.end()) return render::MaterialSetting{s.name, o->value, {}};
            const auto& of = material->asset.settings;
            const auto at = std::ranges::find(of, s.name, &render::MaterialSetting::name);
            return at == of.end() ? render::MaterialSetting{s.name, s.value, {}} : *at;
        },
        .set = [&](render::MaterialSetting to, const std::string&) {
            if (const auto o = own(to.name); o != values.values.end()) o->value = to.value;
            else values.values.push_back({to.name, to.value});
            changed = true;
        },
        .own = [&](const render::ShaderSetting& s) { return own(s.name) != values.values.end(); },
        .textures = false,
    };
    shaderSettingRows(ctx, material->shader->asset, rows);
    if (ui::secondaryButton("##clearSettings", icons::kRotateCw, "Back to the Material's", {ImGui::GetContentRegionAvail().x, metrics().inputHeight}, values.values.empty())) {
        values.values.clear();
        changed = true;
    }
    ui::debugRect("clear-settings");
    if (changed) ctx.commands->markEdit();
    return changed;
}

namespace {
const render::CachedModel* changingModel(EditorContext& ctx, scene::EntityId id) {
    const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(id);
    if (!mesh || mesh->model.empty() || !ctx.models) return nullptr;
    const render::CachedModel* model = ctx.scene->has<scene::Animator3D>(id) ? ctx.models->animated(mesh->model) : ctx.models->get(mesh->model, mesh->part);
    return model && !model->failed && !model->shapes.empty() ? model : nullptr;
}
} // namespace

bool hasMorphs(EditorContext& ctx, scene::EntityId id) { return changingModel(ctx, id) != nullptr; }

void ownShapeButton(EditorContext& ctx, scene::EntityId id) {
    if (ctx.scene->has<scene::MorphTargets>(id) || !hasMorphs(ctx, id)) return;
    if (ui::secondaryButton("##ownShape", icons::kSlidersHorizontal, "Change Its Shape Here", {ImGui::GetContentRegionAvail().x, metrics().inputHeight})) {
        ctx.scene->set(id, scene::MorphTargets{});
        ctx.commands->markEdit("Add Morph Targets");
    }
    ui::debugRect("own-shape");
}

bool drawMorphTargets(EditorContext& ctx, scene::EntityId id, scene::MorphTargets& morphs) {
    const render::CachedModel* model = changingModel(ctx, id);
    if (!model) {
        ui::text("The model has no morph targets.", fonts().regular, metrics().fontUi, colors().textMuted.u32());
        return false;
    }
    const scene::Animator3D* animator = ctx.scene->get<scene::Animator3D>(id);
    bool changed = false;
    for (usize i = 0; i < model->shapes.size(); ++i) {
        const assets::ModelShape& shape = model->shapes[i];
        const auto own = std::ranges::find(morphs.values, shape.name, &scene::MorphValue::name);
        float value = own != morphs.values.end() ? own->value : animator && animator->morphs.size() == model->shapes.size() ? animator->morphs[i] : shape.rest;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (own != morphs.values.end()) // as above: set here
            ImGui::GetWindowDrawList()->AddRectFilled({p.x - 6.0f, p.y + 4.0f}, {p.x - 4.0f, p.y + metrics().inputHeight - 4.0f}, colors().accent.u32(), 1.0f);
        ImGui::PushID(static_cast<int>(i));
        if (floatRow(shape.name.c_str(), value, 0.005f, 0.0f, 1.0f, "%.2f", "0 is none of it, 1 all of it. Set here, it counts in place of what the animations say")) {
            if (own != morphs.values.end()) own->value = value;
            else morphs.values.push_back({shape.name, value});
            changed = true;
        }
        ImGui::PopID();
        ui::debugRect("morph." + shape.name, p, {p.x + ImGui::GetContentRegionAvail().x, p.y + metrics().inputHeight});
    }
    if (ui::secondaryButton("##clearMorphs", icons::kRotateCw, "Back to the Model's", {ImGui::GetContentRegionAvail().x, metrics().inputHeight}, morphs.values.empty())) {
        morphs.values.clear();
        changed = true;
    }
    ui::debugRect("clear-morphs");
    if (changed) ctx.commands->markEdit();
    return changed;
}

} // namespace ayana::editor::inspector
