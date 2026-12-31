// The UI Designer (D-105). See UiDesignerPanel.h.

#include "UiDesignerPanel.h"

#include "../app/EditorCommands.h"
#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/UiKinds.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <tuple>

namespace ayana::editor {

using math::vec2;
using math::vec4;
using scene::EntityId;

namespace {

struct Resolution {
    const char* name;
    vec2 size;
};
// The first is the canvas's own resolution.
constexpr Resolution kResolutions[] = {
    {"Canvas", {0, 0}},          {"1920 x 1080 \xc2\xb7 16:9", {1920, 1080}}, {"1280 x 720 \xc2\xb7 16:9", {1280, 720}},
    {"2560 x 1440 \xc2\xb7 16:9", {2560, 1440}}, {"1366 x 768", {1366, 768}},  {"2400 x 1080 \xc2\xb7 phone", {2400, 1080}},
    {"1080 x 1920 \xc2\xb7 portrait", {1080, 1920}}, {"1024 x 768 \xc2\xb7 4:3", {1024, 768}},
    {"640 x 360 \xc2\xb7 pixel art", {640, 360}},
};

constexpr float kSnap = 8.0f;    // canvas units
constexpr float kHandle = 8.0f;  // points
constexpr float kTurnRing = 26.0f; // points: how far out of a corner still turns the element
constexpr float kTurnStep = 15.0f; // degrees, with Shift

float snapTo(float v, bool on) { return on ? std::round(v / kSnap) * kSnap : v; }

const char* scaleModeName(scene::UiScaleMode m) {
    switch (m) {
    case scene::UiScaleMode::ScaleWithScreen: return "Scale with screen";
    case scene::UiScaleMode::WholeSteps: return "Whole steps";
    case scene::UiScaleMode::ConstantPixels: return "Constant pixels";
    }
    return "";
}

// Where a handle is on a rectangle: corners and edge midpoints, clockwise from the top-left.
ImVec2 handleAt(int h, ImVec2 a, ImVec2 b) {
    const float mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f;
    const ImVec2 at[8] = {a, {mx, a.y}, {b.x, a.y}, {b.x, my}, b, {mx, b.y}, {a.x, b.y}, {a.x, my}};
    return at[h];
}

// Copies one component type's values from `from` to the same objects in `to` (the preview's undo).
template <typename T>
void restoreAll(scene::Scene& to, const scene::Scene& from) {
    for (const EntityId e : from.all())
        if (const T* c = from.get<T>(e); c && to.exists(e))
            if (T* now = to.get<T>(e)) *now = *c;
}

void appendUtf8(std::string& out, unsigned c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

} // namespace

void UiDesignerPanel::setPreview(EditorContext& ctx, bool on) {
    if (on == previewing) return;
    scene::Scene& s = *ctx.scene;
    if (on) {
        if (ctx.playing) return;
        m_previewBackup = std::make_unique<scene::Scene>(s);
        m_previewMessage = "Preview: click, Tab, type and drag as a player would. Esc stops.";
        m_previewMessageTime = ImGui::GetTime();
        m_previewMouseWasDown = false;
        m_drag = Drag::None;
        previewing = true;
        return;
    }
    previewing = false;
    if (m_previewBackup) {
        // Everything the UI changes by itself: values, text, scrolling, and the transient hover, press and focus.
        restoreAll<scene::UiButton>(s, *m_previewBackup);
        restoreAll<scene::UiToggle>(s, *m_previewBackup);
        restoreAll<scene::UiSlider>(s, *m_previewBackup);
        restoreAll<scene::UiTextInput>(s, *m_previewBackup);
        restoreAll<scene::UiScrollView>(s, *m_previewBackup);
        restoreAll<scene::UiCanvas>(s, *m_previewBackup);
        restoreAll<scene::UiTween>(s, *m_previewBackup);
        restoreAll<scene::UiScrollbar>(s, *m_previewBackup);
    }
    m_previewBackup.reset();
    m_previewMessage.clear();
}

void UiDesignerPanel::previewInput(EditorContext& ctx, EntityId canvas, bool hovered) {
    scene::Scene& s = *ctx.scene;
    ImGuiIO& io = ImGui::GetIO();
    scene::UiInput in;
    in.pointerInside = hovered;
    in.pointer = {(io.MousePos.x - m_origin.x) / m_shown, (io.MousePos.y - m_origin.y) / m_shown}; // the texture's pixels
    in.down = io.MouseDown[0] && (hovered || m_previewMouseWasDown);
    in.pressed = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    in.released = m_previewMouseWasDown && !io.MouseDown[0];
    m_previewMouseWasDown = in.down;
    in.wheel = hovered ? io.MouseWheel : 0.0f;
    in.dt = io.DeltaTime;
    if (ImGui::IsWindowFocused()) {
        const auto pressed = [](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };
        in.up = pressed(ImGuiKey_UpArrow);
        in.downKey = pressed(ImGuiKey_DownArrow);
        in.left = pressed(ImGuiKey_LeftArrow);
        in.right = pressed(ImGuiKey_RightArrow);
        in.next = pressed(ImGuiKey_Tab) && !io.KeyShift;
        in.previous = pressed(ImGuiKey_Tab) && io.KeyShift;
        in.submit = pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter) || pressed(ImGuiKey_Space);
        scene::UiInput::Edit& e = in.edit;
        for (const ImWchar ch : io.InputQueueCharacters) appendUtf8(e.typed, static_cast<unsigned>(ch));
        const bool command = io.KeySuper || io.KeyCtrl;
        e.shift = io.KeyShift;
        e.word = io.KeyAlt || (io.KeyCtrl && !io.KeySuper);
        e.left = pressed(ImGuiKey_LeftArrow, true) && !io.KeySuper;
        e.right = pressed(ImGuiKey_RightArrow, true) && !io.KeySuper;
        e.home = pressed(ImGuiKey_Home, true) || (io.KeySuper && pressed(ImGuiKey_LeftArrow, true));
        e.end = pressed(ImGuiKey_End, true) || (io.KeySuper && pressed(ImGuiKey_RightArrow, true));
        e.up = pressed(ImGuiKey_UpArrow, true) && !io.KeySuper;
        e.down = pressed(ImGuiKey_DownArrow, true) && !io.KeySuper;
        e.docStart = io.KeySuper && pressed(ImGuiKey_UpArrow, true);
        e.docEnd = io.KeySuper && pressed(ImGuiKey_DownArrow, true);
        e.command = command;
        e.backspace = pressed(ImGuiKey_Backspace, true);
        e.del = pressed(ImGuiKey_Delete, true);
        e.selectAll = command && pressed(ImGuiKey_A);
        e.copy = command && pressed(ImGuiKey_C);
        e.cut = command && pressed(ImGuiKey_X);
        e.paste = command && pressed(ImGuiKey_V, true);
        if (e.paste)
            if (const char* clip = ImGui::GetClipboardText()) e.pasteText = clip;
        e.enter = pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter);
        e.escape = pressed(ImGuiKey_Escape);
        e.undo = command && pressed(ImGuiKey_Z, true) && !io.KeyShift;
        e.redo = (command && pressed(ImGuiKey_Z, true) && io.KeyShift) || (io.KeyCtrl && !io.KeySuper && pressed(ImGuiKey_Y, true));
    }
    const scene::UiFrame f = [&] {
        const UiDesignerView view(s, !ctx.playing); // what the eye shows is what the preview clicks (D-128)
        return scene::updateUiInput(s, in);
    }();
    if (f.copied) ImGui::SetClipboardText(f.clipboard.c_str());
    if (f.typing) ImGui::GetCurrentContext()->WantTextInputNextFrame = 1; // the OS sends typed text
    // What scripts would be called: shown in the status line (polish 3.17: every event kind).
    for (const scene::UiEvent& ev : f.events) {
        if (!s.exists(ev.element)) continue;
        const char* what = scene::uiEventName(scene::uiEventKind(ev.kind));
        std::string value;
        if (ev.kind == scene::UiEvent::Kind::ValueChanged || ev.kind == scene::UiEvent::Kind::Submit) {
            if (const scene::UiToggle* t = s.get<scene::UiToggle>(ev.element)) value = t->isOn ? " (on)" : " (off)";
            else if (const scene::UiSlider* sl = s.get<scene::UiSlider>(ev.element)) value = std::format(" ({:g})", sl->value);
            else if (const scene::UiTextInput* ti = s.get<scene::UiTextInput>(ev.element)) value = std::format(" (\"{}\")", ti->text);
        }
        const std::vector<scene::UiResolvedCall> calls = scene::uiCallsFor(s, ev);
        std::string targets;
        for (const scene::UiResolvedCall& c : calls)
            targets += std::format("{}{}.{}", targets.empty() ? "" : ", ", s.name(c.target), c.method);
        m_previewMessage = calls.empty() ? std::format("{}: {}{} (calls nothing yet)", s.name(ev.element), what, value)
                                         : std::format("{}: {}{} calls {}", s.name(ev.element), what, value, targets);
        m_previewMessageTime = ImGui::GetTime();
    }
    // Esc stops (after it ends typing, the first time).
    if (ImGui::IsWindowFocused() && !f.typing && ImGui::IsKeyPressed(ImGuiKey_Escape)) setPreview(ctx, false);
    (void)canvas;
}

// The keyboard and gamepad's way through the canvas's buttons (mockup 11): from each one, a curved arrow to the
// one Down reaches (on the right), and a straight one to the one Right reaches when that's on the same row.
void UiDesignerPanel::drawNavigation(EditorContext& ctx, EntityId canvas) {
    const scene::Scene& s = *ctx.scene;
    m_showingArrows = navigationArrows && s.exists(ctx.selected) && s.has<scene::UiButton>(ctx.selected) &&
                      scene::canvasOf(s, ctx.selected) == canvas;
    if (!m_showingArrows) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 col = colors().uiNavArrow.u32();
    const auto box = [&](EntityId e) {
        const scene::UiRect& own = *s.get<scene::UiRect>(e);
        const vec4 r = scene::uiShownBounds(own.screenRect, {own.turned});
        return std::pair{ImVec2{m_origin.x + r.x * m_shown, m_origin.y + r.y * m_shown},
                         ImVec2{m_origin.x + (r.x + r.z) * m_shown, m_origin.y + (r.y + r.w) * m_shown}};
    };
    const auto head = [&](ImVec2 at, ImVec2 dir) {
        const float l = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (l < 1e-3f) return;
        const ImVec2 d{dir.x / l, dir.y / l}, n{-d.y, d.x};
        dl->AddTriangleFilled(at, {at.x - d.x * 8 + n.x * 4.5f, at.y - d.y * 8 + n.y * 4.5f},
                              {at.x - d.x * 8 - n.x * 4.5f, at.y - d.y * 8 - n.y * 4.5f}, col);
    };
    // One menu's way: the selected element's siblings (a column of buttons), or only its own arrows when it
    // sits straight on the canvas among everything else.
    const EntityId group = s.parent(ctx.selected);
    const bool siblings = group != canvas && s.exists(group);
    for (const EntityId e : scene::uiSelectables(s)) {
        if (scene::canvasOf(s, e) != canvas) continue;
        if (siblings ? s.parent(e) != group : e != ctx.selected) continue;
        const auto [a0, a1] = box(e);
        if (const EntityId d = scene::uiNavigateFrom(s, e, 1); d != scene::kNoEntity && scene::canvasOf(s, d) == canvas) {
            const auto [b0, b1] = box(d);
            const ImVec2 from{a1.x + 6.0f, (a0.y + a1.y) * 0.5f + 4.0f}, to{b1.x + 6.0f, (b0.y + b1.y) * 0.5f - 4.0f};
            const float bulge = 14.0f + std::min(40.0f, std::abs(to.y - from.y) * 0.25f);
            const ImVec2 c1{std::max(from.x, to.x) + bulge, from.y}, c2{std::max(from.x, to.x) + bulge, to.y};
            dl->AddBezierCubic(from, c1, c2, to, col, 2.0f);
            head(to, {to.x - c2.x, to.y - c2.y});
        }
        if (const EntityId r = scene::uiNavigateFrom(s, e, 3); r != scene::kNoEntity && scene::canvasOf(s, r) == canvas) {
            const auto [b0, b1] = box(r);
            const float ya = (a0.y + a1.y) * 0.5f, yb = (b0.y + b1.y) * 0.5f;
            if (std::abs(ya - yb) < (a1.y - a0.y) * 0.5f && b0.x > a1.x) { // a row
                const ImVec2 from{a1.x + 3.0f, ya}, to{b0.x - 3.0f, yb};
                dl->AddLine(from, to, col, 2.0f);
                head(to, {to.x - from.x, to.y - from.y});
            }
        }
    }
}

void UiDesignerPanel::dropTarget(EditorContext& ctx, EntityId canvas, EntityId under) {
    if (!ImGui::BeginDragDropTarget()) return;
    scene::Scene& s = *ctx.scene;
    // Into the container under the pointer: a panel, a row, column or grid, else the canvas.
    EntityId parent = under;
    const auto container = [&](EntityId e) {
        const std::string_view t = uiTypeName(s, e);
        return t == "Panel" || t == "Row" || t == "Column" || t == "Grid" || t == "Canvas";
    };
    while (parent != scene::kNoEntity && parent != canvas && !container(parent)) parent = s.parent(parent);
    if (parent == scene::kNoEntity) parent = canvas;
    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadUiKind, ImGuiDragDropFlags_AcceptNoDrawDefaultRect |
                                                                                 ImGuiDragDropFlags_AcceptBeforeDelivery)) {
        const scene::UiRect* pr = parent != canvas ? s.get<scene::UiRect>(parent) : nullptr;
        const vec4 r = pr ? pr->screenRect : vec4{0, 0, m_preview.x, m_preview.y};
        const scene::UiTurn turn = pr ? scene::UiTurn{pr->turned} : scene::UiTurn{};
        ImGui::GetWindowDrawList()->AddQuad(shownPoint(turn.shown({r.x, r.y})), shownPoint(turn.shown({r.x + r.z, r.y})), shownPoint(turn.shown({r.x + r.z, r.y + r.w})),
                                            shownPoint(turn.shown({r.x, r.y + r.w})), colors().accent.u32(), 2.0f);
        if (p->IsDelivery()) {
            EditorCommands::Create what;
            std::memcpy(&what, p->Data, sizeof(what));
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const vec2 at{(mouse.x - m_origin.x) / m_shown / m_canvasScale, (mouse.y - m_origin.y) / m_shown / m_canvasScale};
            createUiElement(ctx, what, parent, vec2{snapTo(at.x, snap), snapTo(at.y, snap)});
        }
    }
    // A UI document or component from the Assets panel: placed inside, where it was dropped (polish 3.18).
    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
        const std::string path(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
        const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
        if (a && a->type == assets::AssetType::Ui) {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const vec2 at{(mouse.x - m_origin.x) / m_shown / m_canvasScale, (mouse.y - m_origin.y) / m_shown / m_canvasScale};
            const EntityId e = ctx.commands->instantiatePrefab(path, parent);
            if (s.exists(e)) {
                placeUiElementAt(ctx, e, {snapTo(at.x, snap), snapTo(at.y, snap)});
                ctx.selectOnly(e);
            }
        }
    }
    ImGui::EndDragDropTarget();
}

UiDesignerPanel::UiDesignerPanel() : Panel("UiDesigner", "UI Designer", icons::kLayoutTemplate) {}
UiDesignerPanel::~UiDesignerPanel() = default;

void UiDesignerPanel::releaseTarget(EditorContext& ctx) {
    if (ctx.uiTexture) ctx.device->destroy(ctx.uiTexture);
    ctx.uiTexture = {};
    ctx.uiWidth = ctx.uiHeight = 0;
}

ImVec2 UiDesignerPanel::shownPoint(vec2 p) const { return {m_origin.x + p.x * m_shown, m_origin.y + p.y * m_shown}; }
vec2 UiDesignerPanel::pixelAt(ImVec2 p) const { return {(p.x - m_origin.x) / m_shown, (p.y - m_origin.y) / m_shown}; }

ImVec2 UiDesignerPanel::toScreen(vec2 p) const {
    return {m_origin.x + p.x * m_canvasScale * m_shown, m_origin.y + p.y * m_canvasScale * m_shown};
}

std::vector<EntityId> UiDesignerPanel::elements(const EditorContext& ctx, EntityId canvas) const {
    std::vector<EntityId> out;
    const scene::Scene& s = *ctx.scene;
    for (const EntityId e : s.all())
        if (e != canvas && s.has<scene::UiRect>(e) && scene::canvasOf(s, e) == canvas &&
            (ctx.playing ? s.isActiveInHierarchy(e) : uiShownInDesigner(s, e))) // the eye (D-128)
            out.push_back(e);
    return out;
}

void UiDesignerPanel::draw(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    scene::Scene& s = *ctx.scene;
    // The canvas: the selection's, else the scene's first.
    EntityId canvas = s.exists(ctx.selected) ? scene::canvasOf(s, ctx.selected) : scene::kNoEntity;
    if (canvas == scene::kNoEntity)
        for (const EntityId e : s.all())
            if (s.has<scene::UiCanvas>(e) && scene::canvasOf(s, e) == e) {
                canvas = e;
                break;
            }
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (canvas == scene::kNoEntity && previewing) setPreview(ctx, false);
    if (canvas == scene::kNoEntity) {
        ctx.uiCanvas = scene::kNoEntity;
        if (ui::emptyState(icon(), "No UI here yet", "Create a canvas, or open a UI document.",
                           {{"##newCanvas", icons::kPlus, "Create Canvas"}}) == 0)
            ctx.commands->create(EditorCommands::Create::UiCanvas);
        return;
    }
    const scene::UiCanvas& cv = *s.get<scene::UiCanvas>(canvas);
    m_preview = m_preset == 0 ? cv.resolution : kResolutions[m_preset].size;
    m_preview = {std::clamp(std::round(m_preview.x), 16.0f, 8192.0f), std::clamp(std::round(m_preview.y), 16.0f, 8192.0f)};

    // The texture the app renders the canvas into, at the previewed resolution.
    const auto pw = static_cast<u32>(m_preview.x), ph = static_cast<u32>(m_preview.y);
    if (!ctx.uiTexture || pw != ctx.uiWidth || ph != ctx.uiHeight) {
        releaseTarget(ctx);
        ctx.uiTexture = ctx.device->createTexture({.width = pw,
                                                   .height = ph,
                                                   .format = rhi::Format::BGRA8Unorm,
                                                   .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                   .debugName = "UiDesigner"});
        ctx.uiWidth = pw;
        ctx.uiHeight = ph;
    }
    ctx.uiVisible = true;
    ctx.uiCanvas = canvas;
    ctx.uiForceState = previewing ? -1 : stateShown;
    // Laid out at the previewed size, for the outlines and the mouse; as the eye shows it (D-128).
    {
        const UiDesignerView view(s, !ctx.playing);
        scene::updateUi(s, m_preview);
    }
    m_canvasScale = s.get<scene::UiCanvas>(canvas)->scale;

    const float barH = 36.0f, statusH = 28.0f;
    ImGui::SetCursorScreenPos({min.x + 10.0f, min.y + (barH - m.inputHeight) * 0.5f});
    toolbar(ctx, canvas);
    if (!s.exists(canvas)) return; // the toolbar can change the scene
    if (previewing && ctx.playing) setPreview(ctx, false);
    canvasView(ctx, canvas, {min.x, min.y + barH}, {avail.x, avail.y - barH - statusH});
    statusLine(ctx, {min.x, min.y + avail.y - statusH}, avail.x);
}

// Add an element, what's shown and how; at the right the zoom and Preview.
void UiDesignerPanel::toolbar(EditorContext& ctx, EntityId canvas) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Scene& s = *ctx.scene;
    const float h = m.inputHeight, gap = 6.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x - 10.0f;

    // The right end first: what's left is for the rest.
    const char* previewLabel = previewing ? "Stop Preview" : "Preview";
    const float pw = ui::textSize(fonts().semibold, m.fontUi, "Stop Preview").x + 40.0f;
    float end = right - pw;
    ImGui::SetCursorScreenPos({end, p.y});
    if (ui::secondaryButton("##preview", previewing ? icons::kSquare : icons::kPlay, previewLabel, {pw, h})) setPreview(ctx, !previewing);
    ui::debugRect("ui-designer.preview");
    if (ImGui::IsItemHovered() && !ui::anyPopupOpen())
        ImGui::SetTooltip("%s", previewing ? "Stop, and put back everything the preview changed (Esc)"
                                           : "Try the UI here: click, Tab, type, drag. Scripts don't run; changes are undone when you stop");
    const float zoomW = 2.0f * h + 52.0f + 8.0f;
    if (end - gap - zoomW > p.x + 430.0f) { // the wheel does it too
        float x = end - gap * 2.0f - zoomW;
        end = x;
        ImGui::SetCursorScreenPos({x, p.y});
        if (ui::iconButton("##out", icons::kMinus, h, "Smaller (or the wheel)")) zoomTo(m_shown / 1.25f);
        ImGui::SetCursorScreenPos({x += h + 4.0f, p.y});
        if (ui::secondaryButton("##fit", nullptr, std::format("{:.0f}%", m_shown * ImGui::GetIO().DisplayFramebufferScale.x * 100.0f), {52.0f, h})) {
            m_zoom = 0.0f;
            m_pan = {};
        }
        ui::debugRect("ui-designer.fit");
        if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("Show the whole canvas");
        ImGui::SetCursorScreenPos({x + 52.0f + 4.0f, p.y});
        if (ui::iconButton("##in", icons::kPlus, h, "Larger (or the wheel)")) zoomTo(m_shown * 1.25f);
        ui::debugRect("ui-designer.in");
    }

    ImGui::SetCursorScreenPos(p);
    ImGui::BeginDisabled(previewing || ctx.playing);
    if (ui::secondaryButton("##add", icons::kPlus, "Element", {92.0f, h})) ui::openMenu("##kinds");
    ImGui::EndDisabled();
    ui::debugRect("ui-designer.add");
    if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("Add an element, inside the selected one");
    float x = ImGui::GetItemRectMax().x + gap;
    if (ui::beginPopup("##kinds", 160.0f)) {
        for (const UiKind& k : uiKinds()) {
            if (ui::iconMenuItem(k.icon, k.label)) createUiElement(ctx, k.create, isUiElement(s, ctx.selected) ? ctx.selected : canvas);
            ui::debugRect(std::string("ui-designer.kind.") + k.label);
        }
        ui::endPopup();
        if (!s.exists(canvas)) return;
    }
    const auto dropdown = [&](const char* id, const char* icon, const std::string& label, const char* tip) {
        const float w = ui::textSize(fonts().regular, m.fontUi, label).x + (icon ? m.iconSize + 8.0f : 0.0f) + 42.0f;
        if (x + w > end - gap) return false; // no room: it's in View, or the Hierarchy
        ImGui::SetCursorScreenPos({x, p.y});
        const bool pressed = ui::dropdownChip(id, icon, label, h, c.bgInput.u32(), c.borderControl.u32(), m.radiusInput, 0.0f);
        ui::debugRect(std::string("ui-designer.") + (id + 2));
        if (ImGui::IsItemHovered() && !ui::anyPopupOpen()) ImGui::SetTooltip("%s", tip);
        x += w + gap;
        return pressed;
    };
    const std::string res = m_preset == 0 ? std::format("{:.0f} x {:.0f}", m_preview.x, m_preview.y) : std::string(kResolutions[m_preset].name);
    if (dropdown("##view", icons::kEye, "View", "Snapping, guides, and how buttons are shown")) ui::openMenu("##views");
    if (dropdown("##res", icons::kMonitorSmartphone, res, "Preview another screen size")) ui::openMenu("##resolutions");
    // The document (mockup 09): the open .ui file, else the canvas.
    const bool document = ctx.sceneFile.ends_with(".ui");
    if (dropdown("##doc", icons::kFile, document ? ctx.sceneFile : s.name(canvas), "The UI shown: a canvas or a UI document")) ui::openMenu("##docs");

    if (ui::beginPopup("##views", 210.0f)) {
        ui::menuItem("Snap to 8 Units", nullptr, &snap);
        ui::menuItem("Safe Area", nullptr, &safeArea);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Where TVs and phones may cut the edges");
        ui::menuItem("Navigation Arrows", nullptr, &navigationArrows);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("From a selected button: where the keyboard and gamepad go");
        ui::menuSeparator();
        if (ui::beginMenu("Show Buttons")) {
            static constexpr const char* kStates[] = {"Normal", "Hover", "Pressed", "Focused", "Disabled"};
            if (ui::menuItem("As They Are", nullptr, stateShown < 0)) stateShown = -1;
            ui::menuSeparator();
            for (int i = 0; i < 5; ++i)
                if (ui::menuItem(kStates[i], nullptr, stateShown == i)) stateShown = i;
            ui::endMenu();
        }
        if (ui::beginMenu("Canvas Size")) {
            for (const scene::UiScaleMode mode : {scene::UiScaleMode::ScaleWithScreen, scene::UiScaleMode::WholeSteps, scene::UiScaleMode::ConstantPixels})
                if (ui::menuItem(scaleModeName(mode), nullptr, s.get<scene::UiCanvas>(canvas)->scaleMode == mode)) {
                    s.get<scene::UiCanvas>(canvas)->scaleMode = mode;
                    ctx.commands->markEdit("Change Scale Mode");
                }
            ui::endMenu();
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##resolutions")) {
        for (int i = 0; i < static_cast<int>(std::size(kResolutions)); ++i) {
            const std::string label = i == 0 ? "The canvas's own size" : kResolutions[i].name;
            if (ui::menuItem(label.c_str(), nullptr, m_preset == i)) m_preset = i;
        }
        ui::endPopup();
    }
    if (ui::beginPopup("##docs")) {
        ui::menuHeading("Canvases in this scene");
        for (const EntityId e : s.all())
            if (s.has<scene::UiCanvas>(e) && scene::canvasOf(s, e) == e && ui::menuItem(s.name(e).c_str(), nullptr, e == canvas))
                ctx.selectOnly(e);
        if (ctx.assets && ctx.openSceneAsset) {
            std::vector<std::string> docs;
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == assets::AssetType::Ui) docs.push_back(a->path);
            std::sort(docs.begin(), docs.end());
            if (!docs.empty()) {
                ui::menuSeparator();
                ui::menuHeading("UI documents");
            }
            for (const std::string& d : docs)
                if (ui::menuItem(d.c_str(), nullptr, document && d.ends_with(ctx.sceneFile))) ctx.openSceneAsset(d);
        }
        ui::endPopup();
    }
}

void UiDesignerPanel::zoomTo(float shown) {
    const float before = m_shown;
    m_zoom = std::clamp(shown, 0.05f, 8.0f);
    m_pan = m_pan * (m_zoom / before); // around the middle
}

// What can be moved of the selection: not a canvas, a locked one, or what a layout places.
std::vector<EntityId> UiDesignerPanel::movable(const EditorContext& ctx) const {
    std::vector<EntityId> out;
    const scene::Scene& s = *ctx.scene;
    for (const EntityId e : ctx.selectedEntities())
        if (s.has<scene::UiRect>(e) && !s.has<scene::UiCanvas>(e) && !isLocked(s, e) && !scene::drivenByLayout(s, e)) out.push_back(e);
    return out;
}

// One element to its parent's edge or middle, several to the edge or middle of them all. `axis` 0 across, 1 down;
// `side` 0 the start, 1 the middle, 2 the end.
void UiDesignerPanel::align(EditorContext& ctx, int axis, int side) {
    scene::Scene& s = *ctx.scene;
    const std::vector<EntityId> list = movable(ctx);
    if (list.empty()) return;
    const auto span = [axis](const vec4& r) { return axis == 0 ? vec2{r.x, r.x + r.z} : vec2{r.y, r.y + r.w}; };
    vec2 to = span(list.size() == 1 ? scene::parentRect(s, list.front()) : s.get<scene::UiRect>(list.front())->rect);
    if (list.size() > 1)
        for (const EntityId e : list) {
            const vec2 r = span(s.get<scene::UiRect>(e)->rect);
            to = {std::min(to.x, r.x), std::max(to.y, r.y)};
        }
    for (const EntityId e : list) {
        scene::UiRect& r = *s.get<scene::UiRect>(e);
        const vec2 is = span(r.rect);
        r.position[axis] += side == 0 ? to.x - is.x : side == 2 ? to.y - is.y : (to.x + to.y - is.x - is.y) * 0.5f;
    }
    ctx.commands->markEdit(list.size() == 1 ? "Align UI Element" : "Align UI Elements");
}

// The six ways to align, over the canvas while something can be moved.
void UiDesignerPanel::alignStrip(EditorContext& ctx, ImVec2 topRight) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const usize count = movable(ctx).size();
    if (count == 0 || previewing || ctx.playing) return;
    constexpr float kButton = 26.0f, kPad = 3.0f, kApart = 7.0f;
    const ImVec2 size{kButton * 6.0f + kApart + kPad * 2.0f, kButton + kPad * 2.0f}, p{topRight.x - size.x, topRight.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, c.bgPanel.u32(), m.radiusButton);
    dl->AddRect(p, {p.x + size.x, p.y + size.y}, c.borderControl.u32(), m.radiusButton);
    static constexpr const char* kNames[2][3] = {{"Left", "Center", "Right"}, {"Top", "Middle", "Bottom"}};
    for (int axis = 0; axis < 2; ++axis)
        for (int side = 0; side < 3; ++side) {
            const ImVec2 at{p.x + kPad + kButton * static_cast<float>(axis * 3 + side) + (axis ? kApart : 0.0f), p.y + kPad};
            ImGui::SetCursorScreenPos(at);
            ImGui::PushID(axis * 3 + side);
            const bool pressed = ImGui::InvisibleButton("##align", {kButton, kButton});
            ImGui::PopID();
            ui::debugRect(std::format("ui-designer.align.{}", kNames[axis][side]));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                dl->AddRectFilled(at, {at.x + kButton, at.y + kButton}, c.bgHover.u32(), m.radiusInput);
                if (!ui::anyPopupOpen()) ImGui::SetTooltip("Align %s%s", kNames[axis][side], count == 1 ? " in its parent" : "");
            }
            // A line, and a long and a short bar against it.
            const ImU32 ink = hovered ? c.textPrimary.u32() : c.iconDefault.u32();
            const float edge = side == 0 ? 6.5f : side == 1 ? 13.0f : 19.5f;
            const auto put = [&](float a0, float b0, float a1, float b1) { // a: along the axis, b: across it
                if (axis == 0) dl->AddRectFilled({at.x + a0, at.y + b0}, {at.x + a1, at.y + b1}, ink);
                else dl->AddRectFilled({at.x + b0, at.y + a0}, {at.x + b1, at.y + a1}, ink);
            };
            put(edge - 0.5f, 5.0f, edge + 0.5f, 21.0f);
            const auto bar = [&](float length, float b) {
                const float a = side == 0 ? edge + 2.0f : side == 1 ? edge - length * 0.5f : edge - 2.0f - length;
                put(a, b, a + length, b + 4.0f);
            };
            bar(11.0f, 7.5f);
            bar(7.0f, 14.5f);
            if (pressed) align(ctx, axis, side);
        }
}

void UiDesignerPanel::canvasView(EditorContext& ctx, EntityId canvas, ImVec2 min, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    scene::Scene& s = *ctx.scene;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (size.x < 20.0f || size.y < 20.0f) return;
    const float fit = std::min((size.x - 40.0f) / m_preview.x, (size.y - 40.0f) / m_preview.y);
    m_shown = m_zoom > 0.0f ? m_zoom : std::max(0.02f, fit);
    const ImVec2 shownSize{m_preview.x * m_shown, m_preview.y * m_shown};
    m_origin = {IM_ROUND(min.x + (size.x - shownSize.x) * 0.5f + m_pan.x), IM_ROUND(min.y + (size.y - shownSize.y) * 0.5f + m_pan.y)};
    const ImVec2 end{m_origin.x + shownSize.x, m_origin.y + shownSize.y};

    dl->PushClipRect(min, {min.x + size.x, min.y + size.y}, true);
    if (const ImTextureID tex = ui::texture(ctx.uiTexture)) dl->AddImage(tex, m_origin, end);
    dl->AddRect({m_origin.x - 1.0f, m_origin.y - 1.0f}, {end.x + 1.0f, end.y + 1.0f}, c.borderControl.u32());
    if (safeArea) { // 5% in from each edge, dashed
        const ImVec2 a{m_origin.x + shownSize.x * 0.05f, m_origin.y + shownSize.y * 0.05f};
        const ImVec2 b{end.x - shownSize.x * 0.05f, end.y - shownSize.y * 0.05f};
        const ImU32 col = c.textFaint.withAlpha(0.7f).u32();
        for (float x = a.x; x < b.x; x += 12.0f) {
            dl->AddLine({x, a.y}, {std::min(x + 6.0f, b.x), a.y}, col);
            dl->AddLine({x, b.y}, {std::min(x + 6.0f, b.x), b.y}, col);
        }
        for (float y = a.y; y < b.y; y += 12.0f) {
            dl->AddLine({a.x, y}, {a.x, std::min(y + 6.0f, b.y)}, col);
            dl->AddLine({b.x, y}, {b.x, std::min(y + 6.0f, b.y)}, col);
        }
    }

    // Elements, their outlines, the selection's handles.
    const std::vector<EntityId> list = elements(ctx, canvas);
    // Where an element's rectangle is on the screen before it's turned, and a point of it after (D-440).
    const auto screenRect = [&](EntityId e) {
        const vec4 r = s.get<scene::UiRect>(e)->screenRect; // texture pixels
        return std::pair{shownPoint({r.x, r.y}), shownPoint({r.x + r.z, r.y + r.w})};
    };
    const auto turnOf = [&](EntityId e) { return scene::UiTurn{s.get<scene::UiRect>(e)->turned}; };
    const auto turnedPoint = [&](const scene::UiTurn& t, ImVec2 p) { return shownPoint(t.shown(pixelAt(p))); };
    const auto outline = [&](EntityId e, float thickness) {
        const auto [a, b] = screenRect(e);
        const scene::UiTurn t = turnOf(e);
        if (t.none()) {
            dl->AddRect({a.x - 0.5f, a.y - 0.5f}, {b.x + 0.5f, b.y + 0.5f}, c.uiSelection.u32(), 0.0f, thickness);
            return;
        }
        dl->AddQuad(turnedPoint(t, a), turnedPoint(t, {b.x, a.y}), turnedPoint(t, b), turnedPoint(t, {a.x, b.y}), c.uiSelection.u32(), thickness);
    };
    ImGui::SetCursorScreenPos(min);
    ImGui::SetNextItemAllowOverlap(); // the align buttons are over it
    ImGui::InvisibleButton("##designer", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool activated = ImGui::IsItemActivated(), active = ImGui::IsItemActive();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // The wheel zooms where the mouse is; the middle or right button moves the view. Seen from the next frame.
    if (hovered && !previewing) {
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.0f) {
            const vec2 at{(mouse.x - m_origin.x) / m_shown, (mouse.y - m_origin.y) / m_shown};
            m_zoom = std::clamp(m_shown * std::pow(1.15f, wheel), 0.05f, 8.0f);
            m_pan = {mouse.x - at.x * m_zoom - min.x - (size.x - m_preview.x * m_zoom) * 0.5f,
                     mouse.y - at.y * m_zoom - min.y - (size.y - m_preview.y * m_zoom) * 0.5f};
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) m_panning = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_panning = false;
    if (m_panning) {
        if (m_zoom <= 0.0f) m_zoom = m_shown;
        m_pan = m_pan + vec2{ImGui::GetIO().MouseDelta.x, ImGui::GetIO().MouseDelta.y};
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    // What a scroll view shows of an element (D-110): picked and outlined only there.
    const auto visible = [&](EntityId e, ImVec2 p) {
        return scene::uiShownThrough(s, e, pixelAt(p));
    };
    const auto inView = [&](EntityId e) {
        const vec4 clip = scene::uiClip(s, e), r = scene::uiShownBounds(s.get<scene::UiRect>(e)->screenRect, turnOf(e));
        return clip.z < 0.0f || (r.x < clip.x + clip.z && r.x + r.z > clip.x && r.y < clip.y + clip.w && r.y + r.w > clip.y);
    };
    EntityId under = scene::kNoEntity;
    for (const EntityId e : list) {
        const auto [a, b] = screenRect(e);
        const ImVec2 at = shownPoint(turnOf(e).laidOut(pixelAt(mouse)));
        if (at.x >= a.x && at.x < b.x && at.y >= a.y && at.y < b.y && visible(e, mouse) && !isLocked(s, e))
            under = e; // the last drawn wins; a locked one is clicked through (D-128)
    }
    if (previewing) { // the UI is live: no outlines, handles or editing
        dl->PopClipRect();
        previewInput(ctx, canvas, hovered);
        return;
    }
    dropTarget(ctx, canvas, under);
    // Hover (Figma-like): a blue outline on the element under the pointer, and nothing on the others.
    if (hovered && under != scene::kNoEntity && !ctx.isSelected(under) && inView(under)) outline(under, 1.0f);
    drawNavigation(ctx, canvas);
    const EntityId primary = std::find(list.begin(), list.end(), ctx.selected) != list.end() ? ctx.selected : scene::kNoEntity;
    const bool primaryLocked = primary != scene::kNoEntity && isLocked(s, primary); // outlined, no handles (D-128)
    int overHandle = -1;
    bool overTurn = false; // just out of a corner of the primary one
    // The selection (Figma-like): first its distance guides and anchor, under it; then a blue outline, white
    // handles with blue borders on the primary one, and its size in a blue label below.
    if (primary != scene::kNoEntity) {
        // Distance guides (mockup 09): from the element to its parent's edges on the sides its anchors pin it to
        // (both when it stretches), in canvas units.
        if (!scene::drivenByLayout(s, primary) && turnOf(primary).none()) { // distances to a turned one's sides would say little
            const scene::UiRect& rr = *s.get<scene::UiRect>(primary);
            const vec4 pr = scene::parentRect(s, primary), er = rr.rect;
            const ImU32 lineCol = c.uiSelection.u32();
            const auto label = [&](ImVec2 at, float units) {
                const std::string t = std::format("{:.0f}", units);
                const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, t);
                const ImVec2 lo{at.x - ts.x * 0.5f - 4.0f, at.y - ts.y * 0.5f - 2.0f}, hi{at.x + ts.x * 0.5f + 4.0f, at.y + ts.y * 0.5f + 2.0f};
                dl->AddRectFilled(lo, hi, c.uiSelection.u32(), metrics().radiusSmall);
                ui::drawText(dl, fonts().medium, m.fontCaption, {lo.x + 4.0f, lo.y + 2.0f}, c.uiSelectionText.u32(), t);
            };
            const auto guide = [&](vec2 from, vec2 to, float units) {
                if (std::abs(units) < 0.5f) return;
                const ImVec2 p0 = toScreen(from), p1 = toScreen(to);
                dl->AddLine(p0, p1, lineCol, 1.0f);
                // The number in the middle; past the far end when the guide is too short for it (clear of the
                // handles).
                const float len = std::abs(p1.x - p0.x) + std::abs(p1.y - p0.y);
                const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, std::format("{:.0f}", units));
                const bool horizontal = std::abs(p1.x - p0.x) > std::abs(p1.y - p0.y);
                const float need = (horizontal ? ts.x : ts.y) + 24.0f;
                ImVec2 at{(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};
                if (len < need) { // past the parent's edge: the end farther from the element
                    const ImVec2 ec = toScreen({er.x + er.z * 0.5f, er.y + er.w * 0.5f});
                    const auto dist = [&](ImVec2 q) { return std::abs(q.x - ec.x) + std::abs(q.y - ec.y); };
                    const ImVec2 far = dist(p0) > dist(p1) ? p0 : p1, near = dist(p0) > dist(p1) ? p1 : p0;
                    const float dx = far.x > near.x ? 1.0f : far.x < near.x ? -1.0f : 0.0f;
                    const float dy = far.y > near.y ? 1.0f : far.y < near.y ? -1.0f : 0.0f;
                    at = {far.x + dx * (ts.x * 0.5f + 8.0f), far.y + dy * (ts.y * 0.5f + 6.0f)};
                }
                label(at, units);
            };
            const float cy = er.y + er.w * 0.5f, cx = er.x + er.z * 0.5f;
            const bool stretchX = rr.anchorMax.x - rr.anchorMin.x > 1e-4f, stretchY = rr.anchorMax.y - rr.anchorMin.y > 1e-4f;
            const float midX = (rr.anchorMin.x + rr.anchorMax.x) * 0.5f, midY = (rr.anchorMin.y + rr.anchorMax.y) * 0.5f;
            if (stretchX || midX < 0.5f) guide({pr.x, cy}, {er.x, cy}, er.x - pr.x);
            if (stretchX || midX > 0.5f) guide({er.x + er.z, cy}, {pr.x + pr.z, cy}, pr.x + pr.z - (er.x + er.z));
            if (stretchY || midY < 0.5f) guide({cx, pr.y}, {cx, er.y}, er.y - pr.y);
            if (stretchY || midY > 0.5f) guide({cx, er.y + er.w}, {cx, pr.y + pr.w}, pr.y + pr.w - (er.y + er.w));
        }
        // The anchor point, a small diamond.
        const scene::UiRect& r = *s.get<scene::UiRect>(primary);
        if (r.anchorMin == r.anchorMax) {
            const vec4 pr = scene::parentRect(s, primary);
            const EntityId in = s.parent(primary);
            const scene::UiTurn inside = in != canvas && s.has<scene::UiRect>(in) ? turnOf(in) : scene::UiTurn{};
            const ImVec2 ap = turnedPoint(inside, toScreen({pr.x + pr.z * r.anchorMin.x, pr.y + pr.w * r.anchorMin.y}));
            dl->AddQuadFilled({ap.x, ap.y - 5}, {ap.x + 5, ap.y}, {ap.x, ap.y + 5}, {ap.x - 5, ap.y}, c.uiSelection.u32());
        }
    }
    for (const EntityId e : ctx.selectedEntities()) {
        if (std::find(list.begin(), list.end(), e) == list.end()) continue;
        outline(e, 1.5f);
    }
    if (primary != scene::kNoEntity) {
        const auto [a, b] = screenRect(primary);
        constexpr float kSquare = 7.0f; // the handle drawn; kHandle is the area that grabs it
        const scene::UiTurn turn = turnOf(primary);
        for (int h = 0; h < 8 && !primaryLocked; ++h) {
            const ImVec2 p = turnedPoint(turn, handleAt(h, a, b));
            const ImVec2 lo{IM_ROUND(p.x - kSquare * 0.5f), IM_ROUND(p.y - kSquare * 0.5f)}, hi{lo.x + kSquare, lo.y + kSquare};
            dl->AddRectFilled(lo, hi, c.uiHandleFill.u32());
            dl->AddRect(lo, hi, c.uiSelection.u32(), 0.0f, 1.0f);
            if (std::abs(mouse.x - p.x) <= kHandle && std::abs(mouse.y - p.y) <= kHandle) overHandle = h;
        }
        // Out of a corner: turns it. The pivot shows what it turns around.
        const ImVec2 flat = shownPoint(turn.laidOut(pixelAt(mouse)));
        if (overHandle < 0 && !primaryLocked && (flat.x < a.x || flat.x > b.x) && (flat.y < a.y || flat.y > b.y))
            for (const int h : {0, 2, 4, 6}) {
                const ImVec2 p = handleAt(h, a, b);
                overTurn = overTurn || (std::abs(flat.x - p.x) <= kTurnRing && std::abs(flat.y - p.y) <= kTurnRing);
            }
        if (overTurn || m_drag == Drag::Turn) {
            const vec2 pivot = s.get<scene::UiRect>(primary)->pivot;
            const ImVec2 at = turnedPoint(turn, {a.x + (b.x - a.x) * pivot.x, a.y + (b.y - a.y) * pivot.y});
            dl->AddCircleFilled(at, 4.0f, c.uiHandleFill.u32());
            dl->AddCircle(at, 4.0f, c.uiSelection.u32(), 0, 1.5f);
        }
        // The size, in canvas units, in a label under it.
        const scene::UiRect& sr = *s.get<scene::UiRect>(primary);
        const std::string dims = m_drag == Drag::Turn ? std::format("{:.0f}\xc2\xb0", sr.rotation) : std::format("{:.0f} \xc3\x97 {:.0f}", sr.rect.z, sr.rect.w);
        const ImVec2 ts = ui::textSize(fonts().medium, m.fontCaption, dims);
        const vec4 box = scene::uiShownBounds(sr.screenRect, turn);
        const ImVec2 below = shownPoint({box.x + box.z * 0.5f, box.y + box.w});
        const ImVec2 lo{IM_ROUND(below.x - ts.x * 0.5f - 6.0f), below.y + 8.0f}, hi{lo.x + ts.x + 12.0f, lo.y + ts.y + 4.0f};
        dl->AddRectFilled(lo, hi, c.uiSelection.u32(), metrics().radiusSmall);
        ui::drawText(dl, fonts().medium, m.fontCaption, {lo.x + 6.0f, lo.y + 2.0f}, c.uiSelectionText.u32(), dims);
    }
    if (hovered && overHandle >= 0) {
        // The arrow for where the handle is seen: an eighth of a turn is one handle on.
        const vec4 t = s.get<scene::UiRect>(primary)->turned;
        const int seen = (overHandle + static_cast<int>(std::lround(std::atan2(t.y, t.x) / 0.78539816f)) + 8) % 4;
        ImGui::SetMouseCursor(seen == 1 ? ImGuiMouseCursor_ResizeNS : seen == 3 ? ImGuiMouseCursor_ResizeEW : seen == 0 ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
    } else if (hovered && overTurn) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    dl->PopClipRect();

    // Mouse: select, move, resize.
    if (activated) {
        m_dragStart = mouse;
        m_grabs.clear();
        m_drag = Drag::None;
        if (overHandle >= 0 && primary != scene::kNoEntity) {
            m_drag = Drag::Resize;
            m_handle = overHandle;
        } else if (overTurn && !(ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper)) {
            m_drag = Drag::Turn;
        } else if (under != scene::kNoEntity) {
            if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) ctx.toggleSelected(under);
            else if (!ctx.isSelected(under)) ctx.selectOnly(under);
            if (ctx.isSelected(under)) m_drag = Drag::Move;
        } else {
            ctx.selectOnly(canvas);
        }
        if (m_drag != Drag::None) {
            // The primary first: snapping follows it.
            std::vector<EntityId> grab = m_drag != Drag::Move ? std::vector<EntityId>{primary} : ctx.selectedEntities();
            std::stable_partition(grab.begin(), grab.end(), [&](EntityId e) { return e == ctx.selected; });
            for (const EntityId e : grab)
                if (const scene::UiRect* r = s.get<scene::UiRect>(e);
                    r && std::find(list.begin(), list.end(), e) != list.end() && !isLocked(s, e))
                    m_grabs.push_back({s.guid(e), r->position, r->size, r->rect, r->rotation});
        }
    }
    if (active && m_drag != Drag::None && !m_grabs.empty()) drag(ctx);
    if (!active) m_drag = Drag::None;
    alignStrip(ctx, {min.x + size.x - 10.0f, min.y + 6.0f});
    // Keys: nudge.
    if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && primary != scene::kNoEntity) {
        const float step = ImGui::GetIO().KeyShift ? kSnap : 1.0f;
        vec2 by{};
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) by.x -= step;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) by.x += step;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) by.y -= step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) by.y += step;
        if (by.x != 0.0f || by.y != 0.0f) nudge(ctx, by);
    }
}

void UiDesignerPanel::drag(EditorContext& ctx) {
    scene::Scene& s = *ctx.scene;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float unit = std::max(1e-4f, m_shown * m_canvasScale); // points per canvas unit
    // How far the mouse went, along the sides of what's turned by `t`.
    const auto along = [&](const scene::UiTurn& t) { return (t.laidOut(pixelAt(mouse)) - t.laidOut(pixelAt(m_dragStart))) * (m_shown / unit); };
    if (std::abs(mouse.x - m_dragStart.x) < 1.0f && std::abs(mouse.y - m_dragStart.y) < 1.0f) return;
    const Grab& first = m_grabs.front();
    if (m_drag == Drag::Move) {
        // The primary's top-left snaps; the others move with it.
        const auto within = [&](EntityId e) { // what it's moved in
            const scene::UiRect* p = s.get<scene::UiRect>(s.parent(e));
            return p ? scene::UiTurn{p->turned} : scene::UiTurn{};
        };
        const scene::UiTurn primary = within(s.find(first.element));
        const vec2 d = along(primary);
        const vec2 by{snapTo(first.rect.x + d.x, snap) - first.rect.x, snapTo(first.rect.y + d.y, snap) - first.rect.y};
        for (const Grab& g : m_grabs) {
            const EntityId e = s.find(g.element);
            if (scene::drivenByLayout(s, e)) continue; // its layout places it (D-106)
            const scene::UiTurn t = within(e);
            const vec2 own = t.v == primary.v ? by : t.laidOut(primary.shown(by)) - t.laidOut(primary.shown({0.0f, 0.0f}));
            if (scene::UiRect* r = s.get<scene::UiRect>(e)) r->position = g.position + own;
        }
        ctx.commands->markEdit("Move UI Element");
        return;
    }
    scene::UiRect* r = s.get<scene::UiRect>(s.find(first.element));
    if (!r) return;
    if (m_drag == Drag::Turn) {
        const scene::UiRect* p = s.get<scene::UiRect>(s.parent(s.find(first.element)));
        const scene::UiTurn in = p ? scene::UiTurn{p->turned} : scene::UiTurn{};
        const vec2 pivot = in.shown(vec2{first.rect.x + first.rect.z * r->pivot.x, first.rect.y + first.rect.w * r->pivot.y} * m_canvasScale);
        const vec2 from = pixelAt(m_dragStart) - pivot, to = pixelAt(mouse) - pivot;
        float angle = first.rotation - (std::atan2(to.y, to.x) - std::atan2(from.y, from.x)) * 180.0f / 3.14159265f; // y goes down
        angle = std::round(ImGui::GetIO().KeyShift ? std::round(angle / kTurnStep) * kTurnStep : angle);
        r->rotation = angle - std::ceil((angle - 180.0f) / 360.0f) * 360.0f; // -180 (not itself) to 180
        ctx.commands->markEdit("Turn UI Element");
        return;
    }
    const vec2 d = along(scene::UiTurn{r->turned});
    const bool fromCenter = ImGui::GetIO().KeyAlt;
    const int h = m_handle;
    const bool left = h == 0 || h == 6 || h == 7, right = h == 2 || h == 3 || h == 4;
    const bool top = h == 0 || h == 1 || h == 2, bottom = h == 4 || h == 5 || h == 6;
    vec2 pos = first.position, size = first.size;
    for (int axis = 0; axis < 2; ++axis) {
        const bool lo = axis == 0 ? left : top, hi = axis == 0 ? right : bottom;
        if (!lo && !hi) continue;
        const float start = axis == 0 ? first.rect.x : first.rect.y, extent = axis == 0 ? first.rect.z : first.rect.w;
        const float p = r->pivot[axis];
        float dsize = 0.0f, dpos = 0.0f;
        if (hi) {
            const float moved = snapTo(start + extent + d[axis], snap) - (start + extent);
            dsize = fromCenter ? 2.0f * moved : moved;
            dpos = fromCenter ? moved * (2.0f * p - 1.0f) : moved * p;
        } else {
            const float moved = snapTo(start + d[axis], snap) - start;
            dsize = fromCenter ? -2.0f * moved : -moved;
            dpos = fromCenter ? -moved * (2.0f * p - 1.0f) : moved * (1.0f - p);
        }
        if (extent + dsize < 1.0f) continue; // not inside out
        size[axis] += dsize;
        pos[axis] += dpos;
    }
    r->position = pos;
    r->size = size;
    // It grew where the mouse is, and the other side stays where it was, turned too.
    scene::uiKeepShown(*r, scene::parentRect(s, s.find(first.element)), {first.rect.x + first.rect.z * r->pivot.x, first.rect.y + first.rect.w * r->pivot.y});
    ctx.commands->markEdit("Resize UI Element");
}

void UiDesignerPanel::nudge(EditorContext& ctx, vec2 by) {
    scene::Scene& s = *ctx.scene;
    for (const EntityId e : ctx.selectedEntities())
        if (scene::UiRect* r = s.get<scene::UiRect>(e); r && !s.has<scene::UiCanvas>(e) && !isLocked(s, e)) r->position += by;
    ctx.commands->markEdit("Nudge UI Element");
}

void UiDesignerPanel::statusLine(EditorContext& ctx, ImVec2 min, float width) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const scene::Scene& s = *ctx.scene;
    std::string what = "Click an element to select it";
    if (previewing) {
        const float y = IM_ROUND(min.y + 6.0f);
        ui::drawText(dl, fonts().regular, m.fontUi, {min.x + 14.0f, y}, c.accentText.u32(), m_previewMessage);
        const char* hint = "Previewing \xc2\xb7 scripts don't run \xc2\xb7 Esc stops";
        const ImVec2 hs = ui::textSize(fonts().regular, m.fontUi, hint);
        ui::drawText(dl, fonts().regular, m.fontUi, {min.x + width - hs.x - 14.0f, y}, c.textMuted.u32(), hint);
        return;
    }
    if (s.exists(ctx.selected))
        if (const scene::UiRect* r = s.get<scene::UiRect>(ctx.selected); r && !s.has<scene::UiCanvas>(ctx.selected)) {
            const scene::AnchorPreset* preset = scene::matchingPreset(*r);
            std::string from = preset ? std::string(preset->name) : std::string("its anchors");
            std::transform(from.begin(), from.end(), from.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            what = std::format("{} \xc2\xb7 {:.0f} \xc3\x97 {:.0f} at ({:.0f}, {:.0f}) from the {}", s.name(ctx.selected), r->rect.z,
                               r->rect.w, r->position.x, r->position.y, from);
            if (scene::drivenByLayout(s, ctx.selected))
                what = std::format("{} \xc2\xb7 {:.0f} \xc3\x97 {:.0f}, placed by the layout on {}", s.name(ctx.selected), r->rect.z,
                                   r->rect.w, s.name(s.parent(ctx.selected)));
            if (r->rotation != 0.0f) what += std::format(" \xc2\xb7 turned {:.4g}\xc2\xb0", r->rotation);
            if (isLocked(s, ctx.selected)) what += " \xc2\xb7 locked"; // D-128
        }
    const float y = IM_ROUND(min.y + 6.0f);
    ui::drawText(dl, fonts().regular, m.fontUi, {min.x + 14.0f, y}, c.textSecondary.u32(), what);
    const char* hint = m_showingArrows ? "Blue arrows: keyboard and gamepad navigation order"
                                       : "Alt resizes from the center \xc2\xb7 Drag outside a corner turns, Shift by 15\xc2\xb0 \xc2\xb7 Arrows nudge 1, Shift 8 \xc2\xb7 Right drag moves the view";
    const ImVec2 hs = ui::textSize(fonts().regular, m.fontUi, hint);
    if (hs.x + ui::textSize(fonts().regular, m.fontUi, what).x + 60.0f < width)
        ui::drawText(dl, fonts().regular, m.fontUi, {min.x + width - hs.x - 14.0f, y},
                     m_showingArrows ? c.uiNavArrow.u32() : c.textMuted.u32(), hint);
}

} // namespace ayana::editor
