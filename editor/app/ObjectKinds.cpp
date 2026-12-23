#include "ObjectKinds.h"

#include <ayana/reflect/Registry.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Tilemap.h>
#include <ayana/scene/Ui.h>

namespace ayana::editor {

ObjectKind objectKind(const scene::Scene& s, scene::EntityId id) {
    switch (s.kind(id)) {
    case scene::EntityKind::Camera: return ObjectKind::Camera;
    case scene::EntityKind::Light: return ObjectKind::Light;
    case scene::EntityKind::Sprite: return ObjectKind::Sprite;
    case scene::EntityKind::Tilemap: return ObjectKind::Tilemap;
    case scene::EntityKind::Mesh: return ObjectKind::Mesh;
    case scene::EntityKind::Particles: return ObjectKind::Effect;
    case scene::EntityKind::Ui: return ObjectKind::Ui;
    case scene::EntityKind::Folder: return ObjectKind::Other;
    case scene::EntityKind::Empty: break;
    }
    // Objects that the scene has no kind for, by what they have.
    if (s.has<scene::AudioSource>(id) || s.has<scene::AudioZone>(id)) return ObjectKind::Audio;
    if (s.has<scene::ParticleEmitter3D>(id) || s.has<scene::Water2D>(id) || s.has<scene::Haze2D>(id) || s.has<scene::Water3D>(id) || s.has<scene::Fluid>(id)) return ObjectKind::Effect;
    if (s.has<scene::Environment3D>(id) || s.has<scene::Weather>(id) || s.has<scene::GlobalIllumination>(id) || s.has<scene::ReflectionProbe>(id) || s.has<scene::GlobalIllumination2D>(id)) return ObjectKind::Light;
    if (s.has<scene::Decal>(id) || s.has<scene::Terrain3D>(id)) return ObjectKind::Mesh;
    return ObjectKind::Other;
}

ObjectKind componentKind(const reflect::TypeInfo& t) {
    const auto is = [&t]<typename... T>() { return ((t.id == reflect::typeId<T>()) || ...); };
    using namespace scene;
    if (is.operator()<CameraComponent, CameraFollow2D>()) return ObjectKind::Camera;
    if (is.operator()<Light, Light2D, GlobalIllumination, ReflectionProbe, GlobalIllumination2D, Environment3D, Weather, ShadowCaster2D>()) return ObjectKind::Light;
    if (is.operator()<SpriteRenderer, SpriteSkin>()) return ObjectKind::Sprite;
    if (is.operator()<Tilemap>()) return ObjectKind::Tilemap;
    if (is.operator()<MeshRenderer, Decal, Terrain3D>()) return ObjectKind::Mesh;
    if (is.operator()<ParticleEmitter2D, ParticleEmitter3D, Water2D, Haze2D, Water3D, Fluid>()) return ObjectKind::Effect;
    if (t.attributes.text("Category") == "Audio") return ObjectKind::Audio;
    if (t.attributes.text("Category") == "UI") return ObjectKind::Ui;
    return ObjectKind::Other;
}

ObjectKind assetKind(assets::AssetType type) {
    switch (type) {
    case assets::AssetType::Texture: return ObjectKind::Sprite;
    case assets::AssetType::Model:
    case assets::AssetType::Material: return ObjectKind::Mesh;
    case assets::AssetType::Audio: return ObjectKind::Audio;
    case assets::AssetType::Ui:
    case assets::AssetType::Font: return ObjectKind::Ui;
    case assets::AssetType::Sky: return ObjectKind::Light;
    default: return ObjectKind::Other;
    }
}

Color kindColor(ObjectKind kind) {
    const ThemeColors& c = colors();
    switch (kind) {
    case ObjectKind::Camera: return c.kindCamera;
    case ObjectKind::Light: return c.kindLight;
    case ObjectKind::Sprite: return c.kindSprite;
    case ObjectKind::Tilemap: return c.kindTilemap;
    case ObjectKind::Mesh: return c.kindMesh;
    case ObjectKind::Effect: return c.kindEffect;
    case ObjectKind::Audio: return c.kindAudio;
    case ObjectKind::Ui: return c.kindUi;
    case ObjectKind::Other: break;
    }
    return c.iconDefault;
}

} // namespace ayana::editor
