// The game UI's element kinds in the editor (polish 3.13). See UiKinds.h.

#include "UiKinds.h"

#include "EditorContext.h"
#include "Icons.h"

#include <ayana/scene/Ui.h>

namespace ayana::editor {

using C = EditorCommands::Create;

std::span<const UiKind> uiKinds() {
    static constexpr UiKind kKinds[] = {
        {"Panel", C::UiPanel, icons::kSquare},
        {"Image", C::UiImage, icons::kImage},
        {"Text", C::UiText, icons::kType},
        {"Button", C::UiButton, icons::kRectangleHorizontal},
        {"Progress", C::UiProgressBar, icons::kGauge},
        {"Toggle", C::UiToggle, icons::kToggleLeft},
        {"Slider", C::UiSlider, icons::kSlidersHorizontal},
        {"Text Input", C::UiTextInput, icons::kTextCursorInput},
        {"Scroll View", C::UiScrollView, icons::kScrollText},
        {"Row", C::UiRow, icons::kColumns3},
        {"Column", C::UiColumn, icons::kRows2},
        {"Grid", C::UiGrid, icons::kGrid},
    };
    return kKinds;
}

const char* uiTypeName(const scene::Scene& s, scene::EntityId e) {
    if (s.has<scene::UiCanvas>(e) && scene::canvasOf(s, e) == e) return "Canvas";
    if (s.has<scene::UiTextInput>(e)) return "Text Input";
    if (s.has<scene::UiScrollView>(e)) return "Scroll View";
    if (s.has<scene::UiSlider>(e)) return "Slider";
    if (s.has<scene::UiToggle>(e)) return "Toggle";
    if (s.has<scene::UiProgressBar>(e)) return "Progress";
    if (s.has<scene::UiButton>(e)) return "Button";
    if (const scene::UiLayout* l = s.get<scene::UiLayout>(e); l && l->enabled)
        return l->mode == scene::UiLayoutMode::Row ? "Row" : l->mode == scene::UiLayoutMode::Column ? "Column" : "Grid";
    if (s.has<scene::UiText>(e)) return "Text";
    if (const scene::UiImage* i = s.get<scene::UiImage>(e); i && !i->texture.empty()) return "Image";
    if (s.has<scene::UiCanvas>(e)) return "Canvas";
    return "Panel";
}

const char* uiTypeIcon(const scene::Scene& s, scene::EntityId e) {
    const std::string_view name = uiTypeName(s, e);
    if (name == "Canvas") return icons::kLayers;
    for (const UiKind& k : uiKinds())
        if (name == k.label) return k.icon;
    return icons::kSquare;
}

bool isUiElement(const scene::Scene& s, scene::EntityId e) {
    if (!s.exists(e)) return false;
    if (s.has<scene::UiCanvas>(e)) return true;
    return s.has<scene::UiRect>(e) && scene::canvasOf(s, e) != scene::kNoEntity;
}

scene::EntityId createUiElement(EditorContext& ctx, C kind, scene::EntityId parent, std::optional<math::vec2> at) {
    scene::Scene& s = *ctx.scene;
    const scene::EntityId e = ctx.commands->create(kind, parent);
    if (!s.exists(e)) return e;
    if (at)
        if (scene::UiRect* r = s.get<scene::UiRect>(e); r && !scene::drivenByLayout(s, e)) {
            // The rectangle it gets inside its parent, then moved so its centre is at the point.
            const math::vec4 pr = scene::parentRect(s, e);
            const math::vec4 now = scene::layoutRect(*r, pr);
            const math::vec2 shift{at->x - (now.x + now.z * 0.5f), at->y - (now.y + now.w * 0.5f)};
            r->position += shift;
            ctx.commands->markEdit();
        }
    ctx.selectOnly(e);
    return e;
}

} // namespace ayana::editor
