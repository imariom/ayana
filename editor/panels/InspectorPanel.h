#pragma once

#include "Panel.h"

#include <future>
#include <optional>
#include <functional>

#include <ayana/reflect/Type.h>
#include <ayana/scene/Components.h>

#include <string>

#include <unordered_map>

namespace ayana::editor {

class InspectorPanel final : public Panel {
public:
    InspectorPanel();
    SizeLimits sizeLimits() const override { return {{310.0f, 200.0f}, {600.0f, FLT_MAX}}; }
    void draw(EditorContext& ctx) override;
    void drawInspector(EditorContext& ctx);
    std::vector<HeaderAction> headerActions() const override;
    const char* headerBadge(const EditorContext& ctx) const override { return ctx.playing ? "LIVE VALUES" : nullptr; }
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    // Component bodies with UI beyond the generated fields (D-035). Return true on change.
    void drawMeshRenderer(EditorContext& ctx, scene::EntityId id, scene::MeshRenderer& mr, const std::vector<scene::MeshRenderer*>& others);
    void drawTilemap(EditorContext& ctx, scene::Tilemap& tm);
    void drawAudioSourceExtras(EditorContext& ctx, scene::AudioSource& src);
    void drawNavigationExtras(EditorContext& ctx, scene::EntityId id, const scene::NavigationMesh& nav);
    void drawWorldStreamerExtras(EditorContext& ctx, const scene::WorldStreamer& world); // its cells (D-288)
    void drawScatterExtras(EditorContext& ctx, scene::EntityId id, scene::Scatter& scatter); // its brush (D-296)
    void drawParticleExtras(EditorContext& ctx, scene::EntityId id, scene::ParticleEmitter2D& emitter);
    // An asset picked in the Assets panel: its import settings (InspectorAsset.cpp, D-205).
    bool showsAsset(EditorContext& ctx);
    void drawAsset(EditorContext& ctx);
    void drawAssetInfo(EditorContext& ctx, const assets::AssetInfo& a); // one without settings (InspectorAssetInfo.cpp, D-329)
    void readFacts(EditorContext& ctx, const assets::AssetInfo& a);
    struct AssetFacts { // read once for each version of the file
        std::string path;
        u64 revision = 0;
        std::vector<std::pair<const char*, std::string>> rows;
        std::string problem;
        std::string text; // a script's first lines
        usize more = 0;   // and how many aren't shown
        std::future<std::optional<audio::AudioDescription>> sound;
        std::vector<float> peaks;
        float seconds = 0.0f;
        usize usedBy = 0;
        double countedAt = -1.0;
    } m_facts;
    std::string m_lastAsset;
    scene::EntityId m_lastSelected = scene::kNoEntity;
    bool m_showAsset = false;
    float m_scaleEdit = 0.0f; // a model's scale while it's being dragged or typed
    // A material's settings (D-239): shown in the scene as they're changed, and written once the drag or typing is done.
    void drawMaterial(EditorContext& ctx, const std::string& path);
    void finishMaterial(EditorContext& ctx);
    std::string m_materialPath; // the one being changed; empty: none is
    render::MaterialAsset m_materialEdit;
    std::string m_materialChange; // the setting's name, for History
    // A texture's sprites (D-210). True, and what changed in `what`, when `frames` should be kept.
    bool drawFrames(const render::CachedTexture& texture, std::vector<assets::SpriteFrame>& frames,
                    const char*& what);
    std::vector<assets::SpriteFrame> m_frameEdit; // while one is being dragged or typed
    bool m_editingFrames = false;
    int m_frame = 0; // the one shown
    std::function<void()> m_openSlicer;
    static bool pasteAsNewItem(EditorContext& ctx, scene::EntityId id);
    static void pasteAsNew(EditorContext& ctx, scene::EntityId id);
    void addComponentMenu(EditorContext& ctx, scene::EntityId id);

    // Scripts (InspectorScripts.cpp, D-096): a card per script, and the scripts under Add Component.
    void drawScripts(EditorContext& ctx, scene::EntityId id, const scene::Scene* prefab);
    void addScriptMenu(EditorContext& ctx, scene::EntityId id);
    char m_addSearch[64] = {}; // Add Component: what's typed to find one
    void drawLuaProperties(EditorContext& ctx, scene::ScriptEntry& entry);
    void newScriptButton(EditorContext& ctx, scene::EntityId id, const char* idText, std::string& source,
                         const std::function<std::string(const std::string&)>& create);
    void drawScriptClass(EditorContext& ctx, std::string& className, std::vector<scene::ScriptProperty>& overrides,
                         const std::vector<EditorContext::ScriptClassInfo>& classes, const std::string& status,
                         const char* tooltip);
    void drawPropertyOverrides(EditorContext& ctx, std::vector<scene::ScriptProperty>& overrides,
                               const std::vector<scripting::PropertyDecl>& defaults);
    // What the file or class behind a script declares; null when there's none.
    const std::vector<scripting::PropertyDecl>* declaredProperties(EditorContext& ctx, const scene::ScriptEntry& entry);
    std::vector<scene::ScriptProperty> m_live; // while playing: the drawn script's values, as they are now (D-317)
    std::vector<scene::ScriptProperty> m_set;  // and what was changed in the Inspector, for the running script

    // Properties declared by script files, parsed when the file changes.
    struct ScriptDecls {
        i64 modified = -1;
        u64 revision = 0; // with `modified`: a rewrite within one clock tick (D-162)
        std::vector<scripting::PropertyDecl> properties;
        std::vector<std::string> problems;
    };
    std::unordered_map<std::string, ScriptDecls> m_scriptDecls;
    std::string m_navigationError; // why the last Build made nothing
    scene::EntityId m_navigationFor = scene::kNoEntity;
    bool m_allAxes = false; // a 2D object's Transform in full, until the editor closes (D-226)
    scene::EntityId m_fullFor = scene::kNoEntity; // the object that had more set: in full until another is selected
    std::unordered_map<reflect::TypeId, bool> m_expanded; // per component type; open by default
    std::unordered_map<Guid, bool> m_expandedScripts;     // per script card
    bool m_locked = false;
    audio::Voice m_preview; // Audio Source preview
    bool m_modelPicked = false;
    scene::EntityId m_lastEntity = scene::kNoEntity;
    scene::EntityId m_lockedEntity = scene::kNoEntity;
};

} // namespace ayana::editor
