#pragma once

#include "Panel.h"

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
    void drawContent(EditorContext& ctx);
    std::vector<HeaderAction> headerActions() const override;
    const char* headerBadge(const EditorContext& ctx) const override { return ctx.playing ? "LIVE VALUES" : nullptr; }
    void onHeaderAction(EditorContext& ctx, int index) override;

private:
    // Component bodies with UI beyond the generated fields (D-035). Return true on change.
    void drawMeshRenderer(EditorContext& ctx, scene::MeshRenderer& mr);
    void drawTilemap(EditorContext& ctx, scene::Tilemap& tm);
    void drawAudioSourceExtras(EditorContext& ctx, scene::AudioSource& src);
    void drawLuaScriptExtras(EditorContext& ctx, scene::EntityId id, scene::LuaScript& sc);
    void addComponentMenu(EditorContext& ctx, scene::EntityId id);

    void drawScriptProperties(EditorContext& ctx, scene::LuaScript& sc);
    void drawCSharpScriptExtras(EditorContext& ctx, scene::CSharpScript& sc);
    bool newScriptButton(EditorContext& ctx, scene::EntityId id, const char* idText, std::string& className,
                         const std::function<std::string(const std::string&)>& create);
    void drawScriptClass(EditorContext& ctx, std::string& className, std::vector<scene::ScriptProperty>& overrides,
                         const std::vector<EditorContext::ScriptClassInfo>& classes, const std::string& status,
                         const char* tooltip);
    void drawPropertyOverrides(EditorContext& ctx, std::vector<scene::ScriptProperty>& overrides,
                               const std::vector<scene::ScriptProperty>& defaults);

    // Properties declared by script files, parsed when the file changes.
    struct ScriptDecls {
        i64 modified = -1;
        std::vector<scene::ScriptProperty> properties;
        std::vector<std::string> problems;
    };
    std::unordered_map<std::string, ScriptDecls> m_scriptDecls;
    std::unordered_map<reflect::TypeId, bool> m_expanded; // per component type; open by default
    bool m_locked = false;
    audio::Voice m_preview; // Audio Source preview
    bool m_modelPicked = false;
    scene::EntityId m_lastEntity = scene::kNoEntity;
    scene::EntityId m_lockedEntity = scene::kNoEntity;
};

} // namespace ayana::editor
