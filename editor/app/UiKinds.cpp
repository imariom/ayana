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
    if (s.has<scene::UiCanvas>(e)) return "Component"; // a UI document placed inside another UI
    if (s.has<scene::UiTextInput>(e)) return "Text Input";
    if (s.has<scene::UiScrollView>(e)) return "Scroll View";
    if (s.has<scene::UiScrollbar>(e)) return "Scrollbar";
    if (s.has<scene::UiKeyboard>(e)) return "Keyboard";
    if (s.has<scene::UiKeyboardKey>(e)) return "Key";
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
    if (name == "Component") return icons::kComponent;
    if (name == "Scrollbar") return icons::kGripVertical;
    if (name == "Keyboard" || name == "Key") return icons::kType;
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
    if (at) placeUiElementAt(ctx, e, *at);
    ctx.selectOnly(e);
    return e;
}

void placeUiElementAt(EditorContext& ctx, scene::EntityId e, math::vec2 at) {
    scene::Scene& s = *ctx.scene;
    scene::UiRect* r = s.get<scene::UiRect>(e);
    if (!r || scene::drivenByLayout(s, e)) return;
    // In something that's turned, the point is where it would be without the turn (D-440).
    if (const scene::UiRect* p = s.get<scene::UiRect>(s.parent(e)))
        if (const scene::UiCanvas* c = s.get<scene::UiCanvas>(scene::canvasOf(s, e)); c && c->scale > 0.0f) at = scene::UiTurn{p->turned}.laidOut(at * c->scale) / c->scale;
    // The rectangle it gets inside its parent, then moved so its centre is at the point.
    const math::vec4 pr = scene::parentRect(s, e);
    const math::vec4 now = scene::layoutRect(*r, pr);
    for (int axis = 0; axis < 2; ++axis)
        if (std::abs(r->anchorMax[axis] - r->anchorMin[axis]) <= 1e-6f)
            r->position[axis] += at[axis] - (axis == 0 ? now.x + now.z * 0.5f : now.y + now.w * 0.5f);
    ctx.commands->markEdit();
}

std::string saveUiComponent(EditorContext& ctx, scene::EntityId element) {
    scene::Scene& s = *ctx.scene;
    if (!s.exists(element) || !s.has<scene::UiRect>(element)) return "not a UI element";
    if (s.has<scene::UiCanvas>(element)) return ctx.commands->createPrefab(element); // a canvas: as it is
    const scene::UiRect old = *s.get<scene::UiRect>(element);
    const scene::EntityId parent = s.parent(element);
    ctx.commands->beginStep("Save as UI Component"); // one undo step: the wrapper, the move, the file
    // The wrapper: the element's place (its rectangle), as a canvas (a UI document's root).
    std::vector<scene::EntityId> siblings = s.children(parent);
    scene::EntityId after = scene::kNoEntity;
    for (usize i = 0; i < siblings.size(); ++i)
        if (siblings[i] == element && i + 1 < siblings.size()) after = siblings[i + 1];
    const scene::EntityId wrapper = s.create(s.uniqueName(s.name(element), parent), parent);
    ctx.commands->reparent(wrapper, parent, after); // where the element was
    scene::UiCanvas canvas;
    s.set(wrapper, canvas);
    s.set(wrapper, old);
    ctx.commands->reparent(element, wrapper, scene::kNoEntity);
    s.info(wrapper).name = s.name(element); // the component's (and its file's) name: the element's, now free
    // The element: its own size, centred in the wrapper (so the document, opened on its own, shows it as it is).
    scene::UiRect inner;
    inner.size = {old.rect.z, old.rect.w};
    s.set(element, inner);
    ctx.commands->markEdit("Save as UI Component");
    const std::string error = ctx.commands->createPrefab(wrapper);
    ctx.commands->endStep();
    return error;
}

// --- The eye and the lock (D-128) ---

namespace {

// The element's own active flag as the designer shows it.
bool shownSelf(const scene::Scene& s, scene::EntityId e) {
    const bool active = s.info(e).active;
    const scene::UiEditorFlags* f = s.get<scene::UiEditorFlags>(e);
    if (!f) return active;
    return active ? !f->hide : f->show;
}

// Sets the flags, removing the component when none is set (scene files keep it only where it matters).
void setFlags(EditorContext& ctx, scene::EntityId e, scene::UiEditorFlags flags, std::string_view step) {
    scene::Scene& s = *ctx.scene;
    if (flags.show || flags.hide || flags.locked) s.set<scene::UiEditorFlags>(e) = flags;
    else s.remove<scene::UiEditorFlags>(e);
    ctx.commands->markEdit(step);
}

} // namespace

bool uiShownInDesignerSelf(const scene::Scene& s, scene::EntityId e) { return s.exists(e) && shownSelf(s, e); }

bool uiShownInDesigner(const scene::Scene& s, scene::EntityId e) {
    for (; s.exists(e); e = s.parent(e))
        if (!shownSelf(s, e)) return false;
    return true;
}

bool lockedSelf(const scene::Scene& s, scene::EntityId e) {
    const scene::UiEditorFlags* f = s.exists(e) ? s.get<scene::UiEditorFlags>(e) : nullptr;
    return f && f->locked;
}

bool isLocked(const scene::Scene& s, scene::EntityId e) {
    for (; s.exists(e); e = s.parent(e))
        if (lockedSelf(s, e)) return true;
    return false;
}

void toggleUiShownInDesigner(EditorContext& ctx, scene::EntityId e) {
    scene::Scene& s = *ctx.scene;
    if (!s.exists(e)) return;
    const scene::UiEditorFlags* now = s.get<scene::UiEditorFlags>(e);
    scene::UiEditorFlags f = now ? *now : scene::UiEditorFlags{};
    const bool shown = shownSelf(s, e);
    if (s.info(e).active) {
        f.hide = shown;
        f.show = false;
    } else {
        f.show = !shown;
        f.hide = false;
    }
    setFlags(ctx, e, f, shown ? "Hide in Designer" : "Show in Designer");
}

void toggleLocked(EditorContext& ctx, scene::EntityId e) {
    scene::Scene& s = *ctx.scene;
    if (!s.exists(e)) return;
    const scene::UiEditorFlags* now = s.get<scene::UiEditorFlags>(e);
    scene::UiEditorFlags f = now ? *now : scene::UiEditorFlags{};
    f.locked = !f.locked;
    setFlags(ctx, e, f, f.locked ? "Lock UI Element" : "Unlock UI Element");
}

UiDesignerView::UiDesignerView(scene::Scene& s, bool apply) : m_scene(s) {
    if (!apply) return;
    for (const scene::EntityId e : s.all()) {
        if (!s.has<scene::UiEditorFlags>(e)) continue;
        const bool game = s.info(e).active, shown = shownSelf(s, e);
        if (game == shown) continue;
        m_changed.emplace_back(e, game);
        s.info(e).active = shown;
    }
}

UiDesignerView::~UiDesignerView() {
    for (const auto& [e, game] : m_changed)
        if (m_scene.exists(e) && m_scene.info(e).active == !game) m_scene.info(e).active = game; // unless changed meanwhile
}

// --- The scene's objects (D-390) ---

bool hiddenInSceneSelf(const scene::Scene& s, scene::EntityId e) {
    const scene::UiEditorFlags* f = s.exists(e) ? s.get<scene::UiEditorFlags>(e) : nullptr;
    return f && f->hide && !isUiElement(s, e);
}

bool hiddenInScene(const scene::Scene& s, scene::EntityId e) {
    for (; s.exists(e); e = s.parent(e))
        if (hiddenInSceneSelf(s, e)) return true;
    return false;
}

bool drawnInScene(const EditorContext& ctx, scene::EntityId e) {
    return ctx.scene->isActiveInHierarchy(e) && (ctx.playing || !hiddenInScene(*ctx.scene, e));
}

namespace {

void setFlag(EditorContext& ctx, const std::vector<scene::EntityId>& objects, bool scene::UiEditorFlags::*flag, bool on, std::string_view step) {
    scene::Scene& s = *ctx.scene;
    bool any = false;
    for (const scene::EntityId e : objects) {
        if (!s.exists(e)) continue;
        const scene::UiEditorFlags* now = s.get<scene::UiEditorFlags>(e);
        scene::UiEditorFlags f = now ? *now : scene::UiEditorFlags{};
        if (f.*flag == on) continue;
        f.*flag = on;
        setFlags(ctx, e, f, step);
        any = true;
    }
    if (any) ctx.commands->markEdit(step);
}

std::vector<scene::EntityId> objectsWith(const scene::Scene& s, bool scene::UiEditorFlags::*flag) {
    std::vector<scene::EntityId> out;
    for (const scene::EntityId e : s.all())
        if (const scene::UiEditorFlags* f = s.get<scene::UiEditorFlags>(e); f && f->*flag && !isUiElement(s, e)) out.push_back(e);
    return out;
}

} // namespace

void setHiddenInScene(EditorContext& ctx, const std::vector<scene::EntityId>& objects, bool on) {
    setFlag(ctx, objects, &scene::UiEditorFlags::hide, on, on ? "Hide in Scene" : "Show in Scene");
}

void setLocked(EditorContext& ctx, const std::vector<scene::EntityId>& objects, bool on) {
    setFlag(ctx, objects, &scene::UiEditorFlags::locked, on, on ? "Lock" : "Unlock");
}

std::vector<scene::EntityId> hiddenObjects(const scene::Scene& s) { return objectsWith(s, &scene::UiEditorFlags::hide); }
std::vector<scene::EntityId> lockedObjects(const scene::Scene& s) { return objectsWith(s, &scene::UiEditorFlags::locked); }

SceneEyeView::SceneEyeView(scene::Scene& s, bool apply) : m_scene(s) {
    if (!apply) return;
    for (const scene::EntityId e : hiddenObjects(s)) {
        if (!s.info(e).active) continue;
        m_hidden.push_back(e);
        s.info(e).active = false;
    }
}

SceneEyeView::~SceneEyeView() {
    for (const scene::EntityId e : m_hidden)
        if (m_scene.exists(e)) m_scene.info(e).active = true;
}

} // namespace ayana::editor
