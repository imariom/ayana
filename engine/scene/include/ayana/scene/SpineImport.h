#pragma once

// Characters made in Spine (TODO 6.5, D-378): the JSON export is placed as a prefab with a Sprite Skin, its animations are
// clips ("Art/hero.json#run"), and the file itself is an animator with a state for each. Nothing is converted: saving it
// again in Spine updates all of them.

#include "ayana/assets/SpineFile.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/SpriteSkin.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::scene {

// Where each bone is, in Spine's units, `seconds` into an animation (null: as it's set up), its constraints done.
std::vector<Place2D> spinePose(const assets::SpineFile& file, const assets::SpineAnimation* animation, float seconds);

// The skin: its bones, points, slots and parts, `unit` of the sprite's units to one of Spine's. What can't be drawn is in `warnings`.
SpriteSkin spineSkin(const assets::SpineFile& file, const assets::SpineAtlas& atlas, float unit, std::vector<std::string>& warnings);
// An animation as a clip that loops. Null when it has none by that name.
std::optional<AnimationClip2D> spineClip(const assets::SpineFile& file, std::string_view name);
// A state for each animation; it starts with one called idle, else the first.
AnimatorController2D spineAnimator(const assets::SpineFile& file, std::string_view path);

// The prefab: one object with the skin, the atlas's picture and the file as its animator. loadSceneFile() calls this for such files.
std::optional<Scene> importSpine(const std::filesystem::path& file, std::string* error, const assets::AssetDatabase* assets, std::vector<std::string>& warnings);

} // namespace ayana::scene
