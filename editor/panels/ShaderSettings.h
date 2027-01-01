#pragma once

#include "../app/EditorContext.h"

#include <ayana/render/ShaderAsset.h>

#include <functional>
#include <string>

namespace ayana::scene {
struct MaterialValues;
struct MorphTargets;
}

// The settings of a material's shader (D-354), as the Inspector shows them: on the material, and on an object that has its own.
namespace ayana::editor::inspector {

// A row for each. `value` says what one is now, and `set` takes what it's changed to, with the row's label. `own`: whether to mark it.
struct ShaderSettingRows {
    std::function<render::MaterialSetting(const render::ShaderSetting&)> value;
    std::function<void(render::MaterialSetting, const std::string& label)> set;
    std::function<bool(const render::ShaderSetting&)> own;
    bool textures = true;
};
void shaderSettingRows(EditorContext& ctx, const render::ShaderAsset& shader, const ShaderSettingRows& rows);

// The material an object is drawn with, when it has a shader with settings; else null.
const render::GpuMaterial* shadedMaterial(EditorContext& ctx, scene::EntityId id);
// Under a renderer's material: a button that gives the object its own settings, while it has none.
void ownSettingsButton(EditorContext& ctx, scene::EntityId id);
// What Material Values shows in place of its list, when the object's material has a shader. True when something changed.
bool drawMaterialValues(EditorContext& ctx, scene::EntityId id, scene::MaterialValues& values);

// The same for the shape of its model (morph targets, D-454).
bool hasMorphs(EditorContext& ctx, scene::EntityId id);
void ownShapeButton(EditorContext& ctx, scene::EntityId id);
bool drawMorphTargets(EditorContext& ctx, scene::EntityId id, scene::MorphTargets& morphs);

} // namespace ayana::editor::inspector
