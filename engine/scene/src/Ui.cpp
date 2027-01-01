// Game UI layout and drawing (D-102). See Ui.h.

#include "ayana/scene/Ui.h"

#include "ayana/scene/Localization.h"

#include "ayana/scene/Scene.h"

#include "ayana/platform/InputState.h"
#include "ayana/render/FontCache.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include <utility>

#include "ayana/scene/Sprites.h"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ayana::scene {

using math::vec2;
using math::vec4;

namespace {

constexpr float kWorldUiScale = 2.0f; // world canvases are drawn at twice their canvas units: sharper text (3.27)
bool isWorldCanvas(const UiCanvas& c) { return c.renderMode == UiRenderMode::World; }

// Whether an element is on a world canvas (polish 3.27).
bool onWorldCanvas(const Scene& scene, EntityId e) {
    const EntityId c = canvasOf(scene, e);
    const UiCanvas* cv = c != kNoEntity ? scene.get<UiCanvas>(c) : nullptr;
    return cv && isWorldCanvas(*cv);
}

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

// UI colors are what's shown (sRGB, as in a color picker); the renderer works in linear.
vec4 toLinear(vec4 c) { return {srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z), c.w}; }

vec4 scaled(vec4 r, float s) { return {r.x * s, r.y * s, r.z * s, r.w * s}; }

float fraction(float value, float lo, float hi) { return hi != lo ? std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f; }

// The part of `r` a fraction `t` fills, from the direction's start.
vec4 cut(vec4 r, float t, UiFillDirection d) {
    switch (d) {
    case UiFillDirection::LeftToRight: r.z *= t; break;
    case UiFillDirection::RightToLeft: r.x += r.z * (1.0f - t); r.z *= t; break;
    case UiFillDirection::TopToBottom: r.w *= t; break;
    case UiFillDirection::BottomToTop: r.y += r.w * (1.0f - t); r.w *= t; break;
    }
    return r;
}

// The overlap of two clip rectangles (width < 0: none).
vec4 intersectClip(vec4 a, vec4 b) {
    if (a.z < 0.0f) return b;
    if (b.z < 0.0f) return a;
    const float x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const float x1 = std::min(a.x + a.z, b.x + b.z), y1 = std::min(a.y + a.w, b.y + b.w);
    return {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
}

// --- Text editing (D-111) ---

std::vector<char32_t> codepoints(std::string_view utf8) {
    std::vector<char32_t> out;
    for (usize i = 0; i < utf8.size();) out.push_back(render::nextCodepoint(utf8, i));
    return out;
}

void appendUtf8(std::string& out, char32_t c) {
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

std::string toUtf8(const std::vector<char32_t>& cps, usize from, usize to) {
    std::string out;
    for (usize i = from; i < std::min(to, cps.size()); ++i) appendUtf8(out, cps[i]);
    return out;
}

bool isWordChar(char32_t c) { return c == U'_' || c >= 0x80 || (c < 0x80 && std::isalnum(static_cast<int>(c))); }

// Undo inside the field (polish 3.23): before an edit, the state is saved when it starts a new step. Typed letters
// group into words (a space or punctuation after letters starts the next), deletions group with deletions; a
// paste, a cut, replacing a selection or moving the caret starts a new step.
void beginTextStep(UiTextInput& in, int kind, std::string_view typed) {
    const bool wordBreak = kind == 1 && !typed.empty() && !isWordChar(static_cast<unsigned char>(typed.front()));
    if (kind != 3 && kind == in.lastEdit && !wordBreak && in.caret == in.anchor) return; // the same step goes on
    in.undoStack.push_back({in.text, in.caret, in.anchor});
    if (in.undoStack.size() > 100) in.undoStack.erase(in.undoStack.begin());
    in.redoStack.clear();
    in.lastEdit = kind;
}

// Applies a frame's editing to `in` (its caret and selection in characters). Returns whether the text changed.
bool editText(UiTextInput& in, const UiInput::Edit& k, UiFrame& out) {
    // Undo and redo first: they put back the text and caret.
    if (k.undo || k.redo) {
        std::vector<UiTextSnapshot>& from = k.undo ? in.undoStack : in.redoStack;
        std::vector<UiTextSnapshot>& to = k.undo ? in.redoStack : in.undoStack;
        if (from.empty()) return false;
        to.push_back({in.text, in.caret, in.anchor});
        const UiTextSnapshot back = from.back();
        from.pop_back();
        const bool textChanged = back.text != in.text;
        in.text = back.text;
        in.caret = back.caret;
        in.anchor = back.anchor;
        in.lastEdit = 0;
        in.blink = 0.0f;
        return textChanged;
    }
    std::vector<char32_t> t = codepoints(in.text);
    const i32 n = static_cast<i32>(t.size());
    in.caret = std::clamp(in.caret, 0, n);
    in.anchor = std::clamp(in.anchor, 0, n);
    bool changed = false, moved = false;
    const auto lo = [&] { return std::min(in.caret, in.anchor); };
    const auto hi = [&] { return std::max(in.caret, in.anchor); };
    const auto erase = [&](i32 a, i32 b) {
        if (a >= b) return;
        t.erase(t.begin() + a, t.begin() + b);
        in.caret = in.anchor = a;
        changed = true;
    };
    const auto insert = [&](std::string_view utf8) {
        std::vector<char32_t> add;
        for (const char32_t c : codepoints(utf8))
            if ((c >= 0x20 && c != 0x7F) || (c == U'\n' && in.multiline && !in.password))
                add.push_back(c); // no control characters; line breaks only in a multi-line field
        const i32 kept = static_cast<i32>(t.size()) - (hi() - lo());
        if (in.maxLength > 0) add.resize(static_cast<usize>(std::clamp(in.maxLength - kept, 0, static_cast<i32>(add.size()))));
        if (add.empty()) return;
        erase(lo(), hi());
        t.insert(t.begin() + in.caret, add.begin(), add.end());
        in.caret = in.anchor = in.caret + static_cast<i32>(add.size());
        changed = true;
    };
    const auto wordLeft = [&](i32 at) {
        while (at > 0 && !isWordChar(t[static_cast<usize>(at - 1)])) --at;
        while (at > 0 && isWordChar(t[static_cast<usize>(at - 1)])) --at;
        return at;
    };
    const auto wordRight = [&](i32 at) {
        const i32 size = static_cast<i32>(t.size());
        while (at < size && !isWordChar(t[static_cast<usize>(at)])) ++at;
        while (at < size && isWordChar(t[static_cast<usize>(at)])) ++at;
        return at;
    };
    // One character on or back, its accents with it (D-441).
    const auto joined = [&](i32 at) { return at > 0 && render::joinsPrevious(t, static_cast<usize>(at)); };
    const auto before = [&](i32 at) {
        do --at;
        while (joined(at));
        return at;
    };
    const auto after = [&](i32 at) {
        do ++at;
        while (joined(at));
        return at;
    };
    const auto emoji = [&](i32 at) { // whether one ends there
        const i32 from = before(at);
        return t[static_cast<usize>(from)] >= 0x1F000 || std::find(t.begin() + from, t.begin() + at, char32_t{0xFE0F}) != t.begin() + at;
    };
    const auto moveTo = [&](i32 at) {
        in.caret = std::clamp(at, 0, static_cast<i32>(t.size()));
        if (!k.shift) in.anchor = in.caret;
        moved = true;
    };

    // Which undo step this frame's change belongs to, if it changes anything.
    {
        const bool deleting = (k.backspace && (in.caret > 0 || in.caret != in.anchor)) ||
                              (k.del && (in.caret < n || in.caret != in.anchor));
        if (k.paste || (k.cut && in.caret != in.anchor && !in.password)) beginTextStep(in, 3, {});
        else if (!k.typed.empty()) beginTextStep(in, 1, k.typed);
        else if (deleting) beginTextStep(in, 2, {});
    }
    if (k.selectAll) {
        in.anchor = 0;
        in.caret = static_cast<i32>(t.size());
        moved = true;
    }
    if ((k.copy || k.cut) && lo() < hi() && !in.password) { // a password isn't copied
        out.clipboard = toUtf8(t, static_cast<usize>(lo()), static_cast<usize>(hi()));
        out.copied = true;
        if (k.cut) erase(lo(), hi());
    }
    if (k.paste) insert(k.pasteText);
    if (!k.typed.empty()) insert(k.typed);
    if (k.backspace) {
        if (lo() < hi()) erase(lo(), hi());
        else if (in.caret > 0) erase(k.word ? wordLeft(in.caret) : emoji(in.caret) ? before(in.caret) : in.caret - 1, in.caret); // an accent alone, but a whole emoji
    }
    if (k.del) {
        if (lo() < hi()) erase(lo(), hi());
        else if (in.caret < static_cast<i32>(t.size())) erase(in.caret, k.word ? wordRight(in.caret) : after(in.caret));
    }
    if (in.fromRight ? k.right : k.left) moveTo(lo() < hi() && !k.shift ? lo() : k.word ? wordLeft(in.caret) : before(in.caret));
    if (in.fromRight ? k.left : k.right) moveTo(lo() < hi() && !k.shift ? hi() : k.word ? wordRight(in.caret) : after(in.caret));
    const bool lines = in.multiline && !in.password;
    if (lines) { // the layout knows where lines are: done when the field is next drawn (polish 3.24)
        if (k.up || k.down) {
            in.pendingLines += (k.down ? 1 : 0) - (k.up ? 1 : 0);
            in.pendingExtend = k.shift;
            in.blink = 0.0f;
        }
        if (k.home || k.end) {
            in.pendingEdge = k.end ? 1 : -1;
            in.pendingExtend = k.shift;
            in.blink = 0.0f;
        }
        if (k.docStart) moveTo(0);
        if (k.docEnd) moveTo(static_cast<i32>(t.size()));
    } else {
        if (k.home || k.up || k.docStart) moveTo(0);
        if (k.end || k.down || k.docEnd) moveTo(static_cast<i32>(t.size()));
    }
    if (changed || k.left || k.right || k.home || k.end || k.docStart || k.docEnd) in.wantX = -1.0f;
    if (changed) in.text = toUtf8(t, 0, SIZE_MAX);
    if (moved && !changed) in.lastEdit = 0; // the caret moved: the next edit is a new step
    if (changed || moved) in.blink = 0.0f;
    return changed;
}

// Whether Fit Content sizes this axis: not the cross axis of a row or column whose children stretch across it
// (they take its size; fitting it to theirs would shrink both to nothing).
bool fitsAxis(const UiLayout& l, int axis) {
    if (l.mode == UiLayoutMode::Grid || l.align != UiAlign::Stretch) return true;
    return axis == (l.mode == UiLayoutMode::Row ? 0 : 1);
}

// The size an element asks its parent's layout for: its own, or with Fit Content what its children take (on the
// axes its anchors don't stretch), all the way down (D-106, fixed in 3.11).
vec2 ownSize(const Scene& scene, EntityId e) {
    const UiRect& r = *scene.get<UiRect>(e);
    const UiLayout* l = scene.get<UiLayout>(e);
    if (!l || !l->enabled || !l->fitContent) return r.size;
    std::vector<vec2> sizes;
    for (const EntityId k : scene.children(e))
        if (scene.has<UiRect>(k) && scene.info(k).active) sizes.push_back(ownSize(scene, k));
    const vec2 content = layoutContentSize(*l, sizes);
    vec2 out = r.size;
    for (int axis = 0; axis < 2; ++axis)
        if (std::abs(r.anchorMax[axis] - r.anchorMin[axis]) <= 1e-6f && fitsAxis(*l, axis)) out[axis] = content[axis];
    return out;
}

// The scene's UI objects (a UiRect or a UiCanvas) in display order: scene.all() filtered, without walking all of it
// (polish 6.5). The UI passes ran over every object many times a frame; with 50,000 sprites that cost more than the
// UI did. The UI subtrees are found from the components' own lists, put in display order by their place in the
// hierarchy, and walked.
std::vector<EntityId> uiObjects(const Scene& scene) {
    std::unordered_set<u64> ui;
    const auto collect = [&](std::span<const ecs::Entity> list) {
        for (const ecs::Entity e : list) ui.insert(e.bits());
    };
    if (const auto* rects = scene.world().findPool<UiRect>()) collect(rects->entities());
    if (const auto* canvases = scene.world().findPool<UiCanvas>()) collect(canvases->entities());
    if (ui.empty()) return {};
    // The tops: UI objects with no UI object above them. Each one's place: its index among its siblings at each level.
    std::vector<std::pair<std::vector<usize>, EntityId>> tops;
    for (const u64 bits : ui) {
        const EntityId e = ecs::Entity::fromBits(bits);
        bool covered = false;
        for (EntityId p = scene.parent(e); p != kNoEntity && !covered; p = scene.parent(p)) covered = ui.contains(p.bits());
        if (covered) continue;
        std::vector<usize> place;
        for (EntityId n = e; n != kNoEntity; n = scene.parent(n)) {
            const std::vector<EntityId>& siblings = scene.children(scene.parent(n));
            place.push_back(static_cast<usize>(std::find(siblings.begin(), siblings.end(), n) - siblings.begin()));
        }
        std::reverse(place.begin(), place.end());
        tops.emplace_back(std::move(place), e);
    }
    std::sort(tops.begin(), tops.end(), [](const auto& a, const auto& b) { return a.first < b.first; }); // places differ
    std::vector<EntityId> out;
    out.reserve(ui.size());
    std::vector<EntityId> stack;
    for (const auto& top : tops) {
        stack.assign(1, top.second);
        while (!stack.empty()) {
            const EntityId id = stack.back();
            stack.pop_back();
            if (ui.contains(id.bits())) out.push_back(id);
            const std::vector<EntityId>& kids = scene.children(id);
            stack.insert(stack.end(), kids.rbegin(), kids.rend());
        }
    }
    return out;
}

// What isn't shown, with what it holds: off toggles' checkmarks, and scrollbars with nothing to scroll (3.22).
std::unordered_set<u64> offCheckmarks(const Scene& scene) {
    std::unordered_set<u64> out;
    for (const EntityId e : uiObjects(scene)) {
        if (const UiToggle* t = scene.get<UiToggle>(e); t && !t->isOn && t->checkmark != ecs::Entity{}) out.insert(t->checkmark.bits());
        if (const UiScrollbar* sb = scene.get<UiScrollbar>(e); sb && sb->autoHide) {
            const UiScrollView* sv = scene.exists(sb->scrollView) ? scene.get<UiScrollView>(sb->scrollView) : nullptr;
            const int axis = sb->direction == UiScrollbarDirection::Vertical ? 1 : 0;
            if (!sv || sv->maxScroll[axis] <= 0.0f) out.insert(e.bits());
        }
    }
    return out;
}

// Where a scrollbar's handle goes along its track (canvas units): start and length.
vec2 scrollbarHandle(const Scene& scene, const UiScrollbar& sb, vec4 track) {
    const int axis = sb.direction == UiScrollbarDirection::Vertical ? 1 : 0;
    const UiScrollView* sv = scene.exists(sb.scrollView) ? scene.get<UiScrollView>(sb.scrollView) : nullptr;
    const float trackStart = axis ? track.y : track.x, trackLen = axis ? track.w : track.z;
    if (!sv) return {trackStart, trackLen};
    const UiRect* vr = scene.get<UiRect>(sb.scrollView);
    const float view = vr ? (axis ? vr->rect.w : vr->rect.z) : trackLen;
    const float most = sv->maxScroll[axis];
    const float len = std::min(trackLen, std::max(sb.minHandleSize, trackLen * (view / std::max(1e-3f, view + most))));
    const float t = most > 0.0f ? std::clamp(sv->scroll[axis] / most, 0.0f, 1.0f) : 0.0f;
    return {trackStart + (trackLen - len) * t, len};
}

bool hiddenBy(const Scene& scene, const std::unordered_set<u64>& off, EntityId e) {
    if (off.empty()) return false;
    for (EntityId at = e; at != kNoEntity && scene.exists(at); at = scene.parent(at))
        if (off.contains(at.bits())) return true;
    return false;
}

// What value displays do to other elements this frame (D-109): fills cut to a fraction, handles moved to one.
struct ValueShows {
    struct Fill {
        float t;
        UiFillDirection direction;
    };
    struct Handle {
        EntityId slider;
        float t;
        UiFillDirection direction;
    };
    std::unordered_map<u64, Fill> fills;
    std::unordered_map<u64, Handle> handles;
};

ValueShows valueShows(const Scene& scene) {
    ValueShows out;
    for (const EntityId e : uiObjects(scene)) {
        if (const UiProgressBar* b = scene.get<UiProgressBar>(e)) {
            const EntityId f = scene.exists(b->fill) ? b->fill : e;
            out.fills[f.bits()] = {fraction(b->value, b->min, b->max), b->direction};
        }
        if (const UiSlider* sl = scene.get<UiSlider>(e)) {
            const float t = fraction(sl->value, sl->min, sl->max);
            if (scene.exists(sl->fill)) out.fills[sl->fill.bits()] = {t, sl->direction};
            if (scene.exists(sl->handle) && sl->handle != e) out.handles[sl->handle.bits()] = {e, t, sl->direction};
        }
    }
    return out;
}

std::vector<char32_t> codepoints(std::string_view utf8);
std::string toUtf8(const std::vector<char32_t>& cps, usize from, usize to);
vec4 intersectClip(vec4 a, vec4 b);

// What an element is cut to: a box on the screen, and one more rectangle that's turned (the innermost of those: what several, each turned
// differently, would leave together isn't a rectangle).
struct Clip {
    vec4 box{0, 0, -1, -1}; // width < 0: none, as below
    vec4 rect{0, 0, -1, -1};
    UiTurn turn;

    Clip with(vec4 r, const UiTurn& t) const {
        Clip out = *this;
        if (t.none()) {
            out.box = intersectClip(box, r);
            return out;
        }
        if (rect.z >= 0.0f && turn.v != t.v) out.box = intersectClip(out.box, uiShownBounds(rect, turn));
        out.rect = rect.z >= 0.0f && turn.v == t.v ? intersectClip(rect, r) : r;
        out.turn = t;
        return out;
    }
    // Nothing of `r`, on an element turned by `t`, is in it for certain.
    bool hides(vec4 r, const UiTurn& t) const {
        const auto apart = [](vec4 a, vec4 b) {
            return b.z >= 0.0f && (a.x >= b.x + b.z || a.y >= b.y + b.w || a.x + a.z <= b.x || a.y + a.w <= b.y);
        };
        return apart(t.none() ? r : uiShownBounds(r, t), box) || (rect.z >= 0.0f && turn.v == t.v && apart(r, rect));
    }
};

struct Drawer {
    render::RenderWorld& out;
    render::TextureCache* textures;
    render::FontCache* fonts;
    Clip clip;               // the scroll views' (D-110)
    UiTurn turn;             // the element's
    int forceState = -1;     // the UI Designer's State preview
    float textScale = 1.0f;  // the player's (D-382)

    void quad(rhi::TextureHandle texture, vec4 rect, vec4 uv, vec4 color, render::SpriteFilter filter) {
        if (rect.z <= 0.0f || rect.w <= 0.0f || color.w <= 0.0f) return;
        if (clip.hides(rect, turn)) return; // scrolled out of view
        out.ui.push_back({.texture = texture, .rect = rect, .uv = uv, .color = color, .clip = clip.box, .filter = filter, .turnedClip = clip.rect, .clipTurn = clip.turn.v});
    }

    void image(const UiImage& img, vec4 px, float scale, const UiButton* button = nullptr) {
        std::string_view path = img.texture;
        vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
        if (button) {
            const int state = forceState >= 0 && button->enabled ? forceState : buttonState(*button);
            if (button->transition == UiTransition::Tint) {
                const vec4 colors[5] = {button->normalColor, button->hoverColor, button->pressedColor, button->focusedColor,
                                        button->disabledColor};
                tint = colors[state];
            } else {
                const std::string* images[5] = {nullptr, &button->hoverImage, &button->pressedImage, &button->focusedImage,
                                                &button->disabledImage};
                if (images[state] && !images[state]->empty()) path = *images[state];
            }
        }
        const render::CachedTexture* tex = !path.empty() && textures ? textures->get(path) : nullptr;
        if (tex && tex->failed) tex = nullptr;
        const render::CachedTexture* plain = textures ? textures->white() : nullptr;
        const rhi::TextureHandle handle = tex ? tex->texture : plain ? plain->texture : rhi::TextureHandle{};
        const vec4 color = toLinear(img.color * tint);
        const render::SpriteFilter filter = img.smooth ? render::SpriteFilter::Linear : render::SpriteFilter::Nearest;
        // The sheet cell, or the texture's own frame.
        const render::FrameView shown = tex ? render::frameView(*tex, img.columns, img.rows, img.frame)
                                            : render::FrameView{.size = {1.0f, 1.0f}};
        const vec4 cell = tex ? tex->inTexture(shown.uv) : shown.uv;
        const vec2 cellPx = shown.size;
        const float unit = scale / std::max(0.01f, img.pixelScale); // screen pixels per image pixel

        switch (tex ? img.mode : (img.mode == UiImageMode::Filled ? UiImageMode::Filled : UiImageMode::Simple)) {
        case UiImageMode::Simple: quad(handle, px, cell, color, filter); return;
        case UiImageMode::Filled: {
            const float f = std::clamp(img.fill, 0.0f, 1.0f);
            vec4 r = px, uv = cell;
            switch (img.fillDirection) {
            case UiFillDirection::LeftToRight:
                r.z *= f;
                uv.z = uv.x + (uv.z - uv.x) * f;
                break;
            case UiFillDirection::RightToLeft:
                r.x += r.z * (1.0f - f);
                r.z *= f;
                uv.x = uv.z - (uv.z - uv.x) * f;
                break;
            case UiFillDirection::TopToBottom:
                r.w *= f;
                uv.w = uv.y + (uv.w - uv.y) * f;
                break;
            case UiFillDirection::BottomToTop:
                r.y += r.w * (1.0f - f);
                r.w *= f;
                uv.y = uv.w - (uv.w - uv.y) * f;
                break;
            }
            quad(handle, r, uv, color, filter);
            return;
        }
        case UiImageMode::Sliced: {
            // Border widths on screen, shrunk to fit a rectangle smaller than its borders.
            float l = img.border.x * unit, t = img.border.y * unit, r = img.border.z * unit, b = img.border.w * unit;
            if (l + r > px.z && l + r > 0.0f) {
                const float k = px.z / (l + r);
                l *= k;
                r *= k;
            }
            if (t + b > px.w && t + b > 0.0f) {
                const float k = px.w / (t + b);
                t *= k;
                b *= k;
            }
            const float xs[4] = {px.x, px.x + l, px.x + px.z - r, px.x + px.z};
            const float ys[4] = {px.y, px.y + t, px.y + px.w - b, px.y + px.w};
            const float du = cell.z - cell.x, dv = cell.w - cell.y;
            const float us[4] = {cell.x, cell.x + du * img.border.x / cellPx.x, cell.z - du * img.border.z / cellPx.x,
                                 cell.z};
            const float vs[4] = {cell.y, cell.y + dv * img.border.y / cellPx.y, cell.w - dv * img.border.w / cellPx.y,
                                 cell.w};
            for (int j = 0; j < 3; ++j)
                for (int i = 0; i < 3; ++i)
                    quad(handle, {xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j]}, {us[i], vs[j], us[i + 1], vs[j + 1]},
                         color, filter);
            return;
        }
        case UiImageMode::Tiled: {
            const float tw = cellPx.x * unit, th = cellPx.y * unit;
            if (tw < 0.5f || th < 0.5f) return;
            const int nx = static_cast<int>(std::ceil(px.z / tw)), ny = static_cast<int>(std::ceil(px.w / th));
            if (static_cast<i64>(nx) * ny > 16384) { // a tile too small for its area: just stretch it
                quad(handle, px, cell, color, filter);
                return;
            }
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const float x = px.x + static_cast<float>(i) * tw, y = px.y + static_cast<float>(j) * th;
                    const float w = std::min(tw, px.x + px.z - x), h = std::min(th, px.y + px.w - y);
                    quad(handle, {x, y, w, h},
                         {cell.x, cell.y, cell.x + (cell.z - cell.x) * w / tw, cell.y + (cell.w - cell.y) * h / th},
                         color, filter);
                }
            return;
        }
        }
    }

    render::FontCache::Entry* fontFor(const UiText& t) {
        if (!fonts) return nullptr;
        render::FontCache::Entry* entry = !t.font.empty() ? fonts->get(t.font) : nullptr;
        return entry ? entry : fonts->defaultFont();
    }

    // The size of what's typed, with the player's text size (D-382) as far as a line of it fits the field.
    float typedSize(const render::FontCache::Entry& entry, const UiText& t, vec4 px, float scale) const {
        const float designed = std::round(std::max(1.0f, t.size * scale));
        float size = std::round(std::max(1.0f, designed * textScale));
        while (size > designed && entry.font->vmetrics(size).lineHeight() > px.w) size -= 1.0f;
        return size;
    }

    // What a selection covers: a rectangle for each stretch of its characters, which needn't be side by side where two directions meet.
    void selection(const render::TextLayout& layout, const UiTextInput& in, vec2 at, float ascent, float height, bool lineEnds) {
        const render::CachedTexture* white = textures ? textures->white() : nullptr;
        const usize from = static_cast<usize>(std::min(in.caret, in.anchor)), to = std::min(static_cast<usize>(std::max(in.caret, in.anchor)), layout.cells.size());
        for (usize i = from; i < to;) {
            float left = layout.cells[i].left, right = layout.cells[i].right;
            const u32 line = layout.cells[i].line;
            for (++i; i < to && layout.cells[i].line == line; ++i) {
                const render::TextLayout::Cell& c = layout.cells[i];
                if (c.left > right + 0.01f || c.right < left - 0.01f) break;
                left = std::min(left, c.left);
                right = std::max(right, c.right);
            }
            if (lineEnds && i < to && layout.cells[i].line != line) right = std::max(right, left + 4.0f); // an empty line shows too
            const float baseline = line < layout.lines.size() ? layout.lines[line].baseline : ascent;
            quad(white ? white->texture : rhi::TextureHandle{}, {at.x + left, std::round(at.y + baseline - ascent), right - left, height}, {0, 0, 1, 1}, toLinear(in.selectionColor),
                 render::SpriteFilter::Linear);
        }
    }

    // A multi-line text input (polish 3.24): wrapped as its UI Text says, left-aligned from the top, scrolled up
    // and down to keep the caret in view; clicks, Up / Down and the line's Home / End placed here (they need the
    // layout). `clip` is already the field's.
    void multilineInput(render::FontCache::Entry& entry, const UiText& t, UiTextInput& in, vec4 px, float scale) {
        render::TextStyle style;
        style.size = typedSize(entry, t, px, scale);
        style.align = render::TextAlign::Left;
        style.direction = t.direction;
        style.valign = render::TextVAlign::Top;
        style.lineSpacing = t.lineSpacing;
        style.wrap = t.wrap;
        style.letterSpacing = t.letterSpacing * scale;
        const render::TextLayout layout = render::FontCache::layout(fonts->fontsFor(entry, in.text), in.text, style, {px.z, 0.0f});
        const std::vector<render::TextLayout::Caret>& carets = layout.carets;
        const i32 last = static_cast<i32>(carets.size()) - 1;
        const render::Font::VMetrics vm = entry.font->vmetrics(style.size);
        const auto baseline = [&](u32 line) {
            return line < layout.lines.size() ? layout.lines[line].baseline : vm.ascent;
        };
        const u32 lineCount = static_cast<u32>(std::max<usize>(1, layout.lines.size()));
        float sc = in.scroll * scale; // vertical, screen pixels
        // The nearest caret on a line to x.
        const auto onLine = [&](u32 line, float x) {
            i32 best = -1;
            for (i32 i = 0; i <= last; ++i)
                if (carets[static_cast<usize>(i)].line == line && !(i < last && layout.cells[static_cast<usize>(i)].joined) &&
                    (best < 0 || std::abs(carets[static_cast<usize>(i)].x - x) < std::abs(carets[static_cast<usize>(best)].x - x)))
                    best = i;
            return std::max(best, 0);
        };
        if (in.clickPending) {
            const float x = in.clickX - px.x, y = in.clickY - (px.y - sc);
            u32 line = 0;
            for (u32 n = 1; n < lineCount; ++n)
                if (std::abs(y - (baseline(n) - vm.ascent * 0.5f)) < std::abs(y - (baseline(line) - vm.ascent * 0.5f))) line = n;
            in.caret = onLine(line, x);
            if (!in.clickExtend) in.anchor = in.caret;
            in.clickPending = false;
            in.wantX = -1.0f;
        }
        in.caret = std::clamp(in.caret, 0, last);
        in.anchor = std::clamp(in.anchor, 0, last);
        if (in.pendingLines != 0) {
            const render::TextLayout::Caret now = carets[static_cast<usize>(in.caret)];
            if (in.wantX < 0.0f) in.wantX = now.x;
            const i64 target = static_cast<i64>(now.line) + in.pendingLines;
            if (target < 0) in.caret = 0;                                  // above the first line: its start
            else if (target >= static_cast<i64>(lineCount)) in.caret = last; // below the last: the end
            else in.caret = onLine(static_cast<u32>(target), in.wantX);
            if (!in.pendingExtend) in.anchor = in.caret;
            in.pendingLines = 0;
        }
        if (in.pendingEdge != 0) {
            const u32 line = carets[static_cast<usize>(in.caret)].line;
            i32 lo = in.caret, hi = in.caret;
            while (lo > 0 && carets[static_cast<usize>(lo - 1)].line == line) --lo;
            while (hi < last && carets[static_cast<usize>(hi + 1)].line == line) ++hi;
            in.caret = in.pendingEdge < 0 ? lo : hi;
            if (!in.pendingExtend) in.anchor = in.caret;
            in.pendingEdge = 0;
            in.wantX = -1.0f;
        }
        // Keep the caret's line in view.
        const render::TextLayout::Caret c = carets[static_cast<usize>(in.caret)];
        const float caretTop = baseline(c.line) - vm.ascent, caretBottom = baseline(c.line) - vm.descent;
        if (in.editing) {
            if (caretTop - sc < 0.0f) sc = caretTop;
            if (caretBottom - sc > px.w) sc = caretBottom - px.w;
            const float most = std::max(0.0f, baseline(lineCount - 1) - vm.descent - px.w);
            sc = std::clamp(sc, 0.0f, most);
        } else {
            sc = 0.0f;
        }
        in.scroll = sc / scale;

        const render::CachedTexture* white = textures ? textures->white() : nullptr;
        const rhi::TextureHandle plain = white ? white->texture : rhi::TextureHandle{};
        const float height = std::round(vm.ascent - vm.descent);
        if (in.editing && in.caret != in.anchor) selection(layout, in, {px.x, px.y - sc}, vm.ascent, height, true);
        in.fromRight = c.line < layout.lines.size() && layout.lines[c.line].rtl;
        UiText lines = t;
        lines.align = render::TextAlign::Left;
        lines.verticalAlign = render::TextVAlign::Top;
        lines.overflow = UiTextOverflow::Visible;
        lines.autoFit = false;
        lines.text = in.text;
        lines.size = style.size / scale;
        const float asked = std::exchange(textScale, 1.0f); // it's in the size
        text(lines, {px.x, px.y - sc, px.z, std::max(px.w, layout.size.y)}, scale);
        textScale = asked;
        const float caretWidth = std::max(1.0f, std::round(scale * 2.0f));
        const float caretX = in.fromRight ? std::clamp(c.x, 0.0f, std::max(0.0f, px.z - caretWidth)) : c.x; // the line begins at the field's right edge
        if (in.editing && std::fmod(in.blink, 1.0f) < 0.5f)
            quad(plain, {std::round(px.x + caretX), std::round(px.y - sc + caretTop), caretWidth, height},
                 {0, 0, 1, 1}, toLinear(in.caretColor), render::SpriteFilter::Nearest);
    }

    // A text input's text (D-111): one line, left-aligned, scrolled to keep the caret in view, with the
    // selection behind it and a blinking caret. Places a pending click's caret (it needs the font).
    void textInput(const UiText& t, UiTextInput& in, vec4 px, float scale) {
        render::FontCache::Entry* entry = fontFor(t);
        if (!entry) return;
        const Clip saved = clip;
        clip = clip.with(px, turn);
        if (in.text.empty() && !in.editing) {
            UiText hint = t;
            hint.text = in.placeholder;
            hint.color = in.placeholderColor;
            hint.wrap = false;
            text(hint, px, scale);
            in.scroll = 0.0f;
            clip = saved;
            return;
        }
        if (in.multiline && !in.password) {
            multilineInput(*entry, t, in, px, scale);
            clip = saved;
            return;
        }
        std::string shown = in.text;
        if (in.password) {
            shown.clear();
            for (usize i = 0, n = codepoints(in.text).size(); i < n; ++i) shown += "\xE2\x80\xA2"; // •
        }
        render::TextStyle style;
        style.size = typedSize(*entry, t, px, scale);
        style.valign = t.verticalAlign;
        style.wrap = false;
        style.letterSpacing = t.letterSpacing * scale;
        style.direction = t.direction;
        const render::TextLayout layout = render::FontCache::layout(fonts->fontsFor(*entry, shown), shown, style, {0.0f, px.w});
        const std::vector<render::TextLayout::Caret>& carets = layout.carets;
        const i32 last = static_cast<i32>(carets.size()) - 1;
        float first = 0.0f, end = 0.0f; // of the carets
        for (const render::TextLayout::Caret& c : carets) {
            first = std::min(first, c.x);
            end = std::max(end, c.x);
        }
        // Text read from right to left begins at the field's right edge, and is scrolled from there: `shift` is where its left end goes.
        const bool back = !layout.lines.empty() && layout.lines[0].rtl;
        const float room = back ? px.z : std::max(px.z, end + 4.0f);
        const float shift = back ? room - layout.size.x : 0.0f;
        const float way = back ? -1.0f : 1.0f;
        if (in.clickPending) {
            const float x = in.clickX - (px.x + shift - way * in.scroll * scale);
            i32 best = 0;
            for (i32 i = 1; i <= last; ++i)
                if (!(i < last && layout.cells[static_cast<usize>(i)].joined) && std::abs(carets[static_cast<usize>(i)].x - x) < std::abs(carets[static_cast<usize>(best)].x - x)) best = i;
            in.caret = best;
            if (!in.clickExtend) in.anchor = best;
            in.clickPending = false;
        }
        in.caret = std::clamp(in.caret, 0, last);
        in.anchor = std::clamp(in.anchor, 0, last);
        in.fromRight = back;
        // Keep the caret in view (2 pixels for the caret itself at the far edge).
        float sc = in.editing ? in.scroll * scale : 0.0f; // from where reading begins
        const float cx = carets[static_cast<usize>(in.caret)].x + shift;
        const float along = back ? px.z - cx : cx;
        if (along - sc > px.z - 2.0f) sc = along - px.z + 2.0f;
        if (along - sc < 0.0f) sc = along;
        sc = std::clamp(sc, 0.0f, std::max(0.0f, (back ? -(first + shift) : end - px.z) + 2.0f));
        in.scroll = sc / scale;

        const render::Font::VMetrics vm = entry->font->vmetrics(style.size);
        const float baseline = layout.lines.empty() ? vm.ascent : layout.lines[0].baseline;
        const float top = std::round(px.y + baseline - vm.ascent), height = std::round(vm.ascent - vm.descent);
        const render::CachedTexture* white = textures ? textures->white() : nullptr;
        const rhi::TextureHandle plain = white ? white->texture : rhi::TextureHandle{};
        const float x0 = px.x - way * sc;
        if (in.editing && in.caret != in.anchor) selection(layout, in, {x0 + shift, px.y}, vm.ascent, height, false);
        UiText line = t;
        line.text = shown;
        line.size = style.size / scale;
        line.align = render::TextAlign::Left;
        line.wrap = false;
        line.overflow = UiTextOverflow::Visible; // the field clips it; what's typed is never shortened
        line.autoFit = false;
        const float asked = std::exchange(textScale, 1.0f); // it's in the size
        text(line, {x0, px.y, room, px.w}, scale);
        textScale = asked;
        if (in.editing && std::fmod(in.blink, 1.0f) < 0.5f) {
            const float caretWidth = std::max(1.0f, std::round(scale * 2.0f));
            const float x = back ? std::clamp(std::round(x0 + cx), px.x, std::max(px.x, px.x + px.z - caretWidth)) : std::round(x0 + cx);
            quad(plain, {x, top, caretWidth, height}, {0, 0, 1, 1}, toLinear(in.caretColor), render::SpriteFilter::Nearest);
        }
        clip = saved;
    }

    // A Key shows its string in the current language (D-191).
    void text(const UiText& source, vec4 px, float scale) {
        if (source.key.empty()) return drawText(source, px, scale);
        UiText t = source;
        t.text = strings().get(source.key);
        drawText(t, px, scale);
    }

    void drawText(const UiText& t, vec4 px, float scale) {
        if (!fonts || t.text.empty()) return;
        render::FontCache::Entry* entry = fontFor(t);
        if (!entry) return;
        render::TextStyle style;
        style.size = std::round(std::max(1.0f, t.size * scale));
        style.align = t.align;
        style.valign = t.verticalAlign;
        style.lineSpacing = t.lineSpacing;
        style.wrap = t.wrap;
        style.letterSpacing = t.letterSpacing * scale;
        style.direction = t.direction;
        const vec2 box{px.z, px.w};
        const std::vector<render::FontCache::Entry*> used = fonts->fontsFor(*entry, t.overflow == UiTextOverflow::Ellipsis ? t.text + "\xE2\x80\xA6" : t.text);
        const auto layoutOf = [&](std::string_view text) { return render::FontCache::layout(used, text, style, box); };
        const auto fits = [&](const render::TextLayout& l) { return l.size.x <= box.x + 0.5f && l.size.y <= box.y + 0.5f; };
        std::string shown = t.text;
        render::TextLayout layout = layoutOf(shown);
        // The player's text size (D-382): as much of it as fits the box, so that nothing is cut off or runs into its neighbours.
        const float designed = style.size, asked = std::round(std::max(1.0f, designed * textScale));
        if (asked < designed || (asked > designed && fits(layout))) {
            style.size = asked;
            layout = layoutOf(shown);
            while (asked > designed && style.size > designed && !fits(layout)) {
                style.size = std::max(designed, std::floor(style.size * 0.95f));
                layout = layoutOf(shown);
            }
        }
        // Auto-fit (polish 3.15): the largest whole-pixel size, down to Min Size, at which it fits.
        if (t.autoFit && !fits(layout)) {
            int lo = static_cast<int>(std::max(1.0f, std::round(std::min(t.minSize, t.size) * scale)));
            int hi = static_cast<int>(style.size) - 1, best = lo;
            while (lo <= hi) {
                const int mid = (lo + hi) / 2;
                style.size = static_cast<float>(mid);
                if (fits(layoutOf(shown))) {
                    best = mid;
                    lo = mid + 1;
                } else {
                    hi = mid - 1;
                }
            }
            style.size = static_cast<float>(best);
            layout = layoutOf(shown);
        }
        // Ellipsis: the longest start that fits with "…" after it.
        if (t.overflow == UiTextOverflow::Ellipsis && !fits(layout)) {
            const std::vector<char32_t> cps = codepoints(t.text);
            usize lo = 0, hi = cps.size(), best = 0;
            const auto cut = [&](usize n) {
                std::string out = toUtf8(cps, 0, n);
                while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
                return out + "\xE2\x80\xA6";
            };
            while (lo <= hi) {
                const usize mid = (lo + hi) / 2;
                if (fits(layoutOf(cut(mid)))) {
                    best = mid;
                    lo = mid + 1;
                } else {
                    if (mid == 0) break;
                    hi = mid - 1;
                }
            }
            shown = cut(best);
            layout = layoutOf(shown);
        }
        const Clip saved = clip;
        if (t.overflow != UiTextOverflow::Visible) clip = clip.with(px, turn);
        // Every glyph in the atlas first, so each page's texture is made once this frame.
        std::vector<const render::AtlasGlyph*> glyphs;
        glyphs.reserve(layout.glyphs.size());
        for (const render::TextLayout::Glyph& g : layout.glyphs)
            glyphs.push_back(&used[g.font]->atlas.glyph(*used[g.font]->font, g.glyph, style.size));
        const render::SpriteFilter filter = t.smooth ? render::SpriteFilter::Linear : render::SpriteFilter::Nearest;
        // A shadow and an outline are of an emoji's shape, not its picture (D-442).
        std::vector<const render::AtlasGlyph*> shapes;
        if ((t.shadow && t.shadowColor.w > 0.0f) || (t.outline && t.outlineColor.w > 0.0f)) {
            shapes = glyphs;
            for (usize i = 0; i < shapes.size(); ++i)
                if (const render::TextLayout::Glyph& g = layout.glyphs[i]; shapes[i]->color) shapes[i] = &used[g.font]->atlas.glyph(*used[g.font]->font, g.glyph, style.size, true);
        }
        const auto pass = [&](const std::vector<const render::AtlasGlyph*>& from, vec2 offset, vec4 color) {
            for (usize i = 0; i < from.size(); ++i) {
                const render::AtlasGlyph& a = *from[i];
                if (!a.visible) continue;
                const vec2 pen = layout.glyphs[i].pen;
                // Whole pixels: the atlas glyph is rasterized at a whole-pixel origin.
                const vec4 r{std::round(px.x + pen.x + offset.x) + a.offset.x,
                             std::round(px.y + pen.y + offset.y) + a.offset.y, a.size.x, a.size.y};
                quad(fonts->page(*used[layout.glyphs[i].font], a.page), r, a.uv, a.color ? vec4{1.0f, 1.0f, 1.0f, color.w} : color, filter);
            }
        };
        if (t.shadow && t.shadowColor.w > 0.0f) pass(shapes, t.shadowOffset * scale, toLinear(t.shadowColor));
        // The outline: the glyphs drawn around each one, eight ways.
        if (t.outline && t.outlineColor.w > 0.0f && t.outlineWidth > 0.0f) {
            const float w = std::max(1.0f, std::round(t.outlineWidth * scale));
            const vec4 col = toLinear(t.outlineColor);
            for (const vec2 d : {vec2{-1, 0}, vec2{1, 0}, vec2{0, -1}, vec2{0, 1}, vec2{-0.7071f, -0.7071f},
                                 vec2{0.7071f, -0.7071f}, vec2{-0.7071f, 0.7071f}, vec2{0.7071f, 0.7071f}})
                pass(shapes, d * w, col);
        }
        pass(glyphs, {}, toLinear(t.color));
        clip = saved;
    }
};

} // namespace

float canvasScale(const UiCanvas& c, vec2 screen) {
    const vec2 res{std::max(1.0f, c.resolution.x), std::max(1.0f, c.resolution.y)};
    switch (c.scaleMode) {
    case UiScaleMode::ConstantPixels: return 1.0f;
    case UiScaleMode::ScaleWithScreen:
    case UiScaleMode::WholeSteps: {
        // Between the width's and the height's scale, evenly in log space (so 2x one way and 0.5x the other meet
        // at 1x).
        const float m = std::clamp(c.match, 0.0f, 1.0f);
        const float s = std::exp(std::log(screen.x / res.x) * (1.0f - m) + std::log(screen.y / res.y) * m);
        if (c.scaleMode == UiScaleMode::WholeSteps) return std::max(1.0f, std::floor(s + 1e-4f));
        return std::max(1e-3f, s);
    }
    }
    return 1.0f;
}

vec4 layoutRect(const UiRect& r, vec4 parent) {
    vec4 out;
    for (int axis = 0; axis < 2; ++axis) {
        const float origin = axis == 0 ? parent.x : parent.y;
        const float extent = axis == 0 ? parent.z : parent.w;
        const float a0 = origin + extent * r.anchorMin[axis];
        const float a1 = origin + extent * r.anchorMax[axis];
        const bool stretched = std::abs(r.anchorMax[axis] - r.anchorMin[axis]) > 1e-6f;
        const float size = stretched ? (a1 - a0) + r.size[axis] : r.size[axis];
        const float pivotAt = stretched ? a0 + (a1 - a0) * r.pivot[axis] + r.position[axis] : a0 + r.position[axis];
        const float start = pivotAt - size * r.pivot[axis];
        if (axis == 0) {
            out.x = start;
            out.z = size;
        } else {
            out.y = start;
            out.w = size;
        }
    }
    return out;
}

void makeUiRoot(Scene& scene, EntityId root) {
    if (!scene.has<UiCanvas>(root)) scene.set<UiCanvas>(root);
    if (!scene.has<UiRect>(root)) {
        UiRect r;
        r.anchorMin = {0.0f, 0.0f};
        r.anchorMax = {1.0f, 1.0f};
        r.size = {0.0f, 0.0f};
        scene.set(root, r);
    }
}

Scene makeUiDocument(std::string_view name) {
    Scene s{std::string(name)};
    makeUiRoot(s, s.create(std::string(name)));
    return s;
}

std::vector<vec4> layoutChildren(const UiLayout& l, vec4 container, const std::vector<vec2>& sizes) {
    std::vector<vec4> out(sizes.size());
    if (sizes.empty()) return out;
    const vec4 in{container.x + l.padding.x, container.y + l.padding.y, std::max(0.0f, container.z - l.padding.x - l.padding.z),
                  std::max(0.0f, container.w - l.padding.y - l.padding.w)};
    const float gap = std::max(0.0f, l.spacing);
    const auto place = [](UiAlign a, float start, float room, float size) {
        switch (a) {
        case UiAlign::Start: return std::pair{start, size};
        case UiAlign::Center: return std::pair{start + (room - size) * 0.5f, size};
        case UiAlign::End: return std::pair{start + room - size, size};
        case UiAlign::Stretch: return std::pair{start, room};
        }
        return std::pair{start, size};
    };
    if (l.mode == UiLayoutMode::Grid) {
        const usize cols = static_cast<usize>(std::max(1, l.columns));
        const usize rows = (sizes.size() + cols - 1) / cols;
        const usize usedCols = std::min(cols, sizes.size());
        const float gridW = static_cast<float>(usedCols) * l.cellSize.x + static_cast<float>(usedCols - 1) * gap;
        const float gridH = static_cast<float>(rows) * l.cellSize.y + static_cast<float>(rows - 1) * gap;
        const float x0 = place(l.justify == UiAlign::Stretch ? UiAlign::Start : l.justify, in.x, in.z, gridW).first;
        const float y0 = place(l.align == UiAlign::Stretch ? UiAlign::Start : l.align, in.y, in.w, gridH).first;
        for (usize i = 0; i < sizes.size(); ++i)
            out[i] = {x0 + static_cast<float>(i % cols) * (l.cellSize.x + gap), y0 + static_cast<float>(i / cols) * (l.cellSize.y + gap),
                      l.cellSize.x, l.cellSize.y};
        return out;
    }
    const int main = l.mode == UiLayoutMode::Row ? 0 : 1, cross = 1 - main;
    const float mainStart = main == 0 ? in.x : in.y, mainRoom = main == 0 ? in.z : in.w;
    const float crossStart = cross == 0 ? in.x : in.y, crossRoom = cross == 0 ? in.z : in.w;
    const float gaps = gap * static_cast<float>(sizes.size() - 1);
    float total = gaps;
    for (const vec2& s : sizes) total += s[main];
    const float shared = (mainRoom - gaps) / static_cast<float>(sizes.size()); // Stretch: equal shares
    float at = l.justify == UiAlign::Center ? mainStart + (mainRoom - total) * 0.5f
               : l.justify == UiAlign::End  ? mainStart + mainRoom - total
                                            : mainStart;
    for (usize i = 0; i < sizes.size(); ++i) {
        const float length = l.justify == UiAlign::Stretch ? std::max(0.0f, shared) : sizes[i][main];
        const auto [c0, cLen] = place(l.align, crossStart, crossRoom, sizes[i][cross]);
        vec4 r;
        r[main] = at;
        r[main + 2] = length;
        r[cross] = c0;
        r[cross + 2] = cLen;
        out[i] = r;
        at += length + gap;
    }
    return out;
}

vec2 layoutContentSize(const UiLayout& l, const std::vector<vec2>& sizes) {
    const float gap = std::max(0.0f, l.spacing);
    vec2 content{};
    if (sizes.empty()) return {l.padding.x + l.padding.z, l.padding.y + l.padding.w};
    if (l.mode == UiLayoutMode::Grid) {
        const usize cols = static_cast<usize>(std::max(1, l.columns));
        const usize usedCols = std::min(cols, sizes.size()), rows = (sizes.size() + cols - 1) / cols;
        content = {static_cast<float>(usedCols) * l.cellSize.x + static_cast<float>(usedCols - 1) * gap,
                   static_cast<float>(rows) * l.cellSize.y + static_cast<float>(rows - 1) * gap};
    } else {
        const int main = l.mode == UiLayoutMode::Row ? 0 : 1, cross = 1 - main;
        content[main] = gap * static_cast<float>(sizes.size() - 1);
        for (const vec2& s : sizes) {
            content[main] += s[main];
            content[cross] = std::max(content[cross], s[cross]);
        }
    }
    return {content.x + l.padding.x + l.padding.z, content.y + l.padding.y + l.padding.w};
}

// --- Turned elements (9.1, D-440) ---

UiTurn UiTurn::about(vec2 point, float degrees) {
    const float a = -degrees * 3.14159265f / 180.0f; // y goes down here
    UiTurn t{{std::cos(a), std::sin(a), 0.0f, 0.0f}};
    const vec2 moved = t.shown(point);
    t.v.z = point.x - moved.x;
    t.v.w = point.y - moved.y;
    return t;
}

UiTurn UiTurn::then(const UiTurn& outer) const {
    if (outer.none()) return *this;
    if (none()) return outer;
    const vec2 move = outer.shown({v.z, v.w});
    return {{v.x * outer.v.x - v.y * outer.v.y, v.y * outer.v.x + v.x * outer.v.y, move.x, move.y}};
}

vec4 uiShownBounds(vec4 r, const UiTurn& turn) {
    if (turn.none()) return r;
    const vec2 c = turn.shown({r.x + r.z * 0.5f, r.y + r.w * 0.5f});
    const float cs = std::abs(turn.v.x), sn = std::abs(turn.v.y);
    const float w = r.z * cs + r.w * sn, h = r.z * sn + r.w * cs;
    return {c.x - w * 0.5f, c.y - h * 0.5f, w, h};
}

vec2 uiShownCenter(const UiRect& r) {
    return UiTurn{r.turned}.shown({r.screenRect.x + r.screenRect.z * 0.5f, r.screenRect.y + r.screenRect.w * 0.5f});
}

namespace {

// How far a tween turns its element now. Someone who asked for less motion sees none of it (D-382).
float tweenAngle(const Scene& scene, EntityId e, bool still) {
    const UiTween* tw = still ? nullptr : scene.get<UiTween>(e);
    return tw ? uiTweenEffect(*tw).angle : 0.0f;
}

} // namespace

// --- Tweens (polish 3.25) ---

bool UiTweenEffect::identity() const {
    return offset.x == 0.0f && offset.y == 0.0f && scale.x == 1.0f && scale.y == 1.0f && angle == 0.0f && alpha == 1.0f && tint == vec4{1, 1, 1, 1};
}

float uiEase(UiEase ease, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    constexpr float kPi = 3.14159265f;
    switch (ease) {
    case UiEase::Linear: return t;
    case UiEase::In: return t * t * t;
    case UiEase::Out: return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    case UiEase::InOut: return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
    case UiEase::Back: { // overshoots, then settles
        const float c1 = 1.70158f, c3 = c1 + 1.0f;
        return 1.0f + c3 * std::pow(t - 1.0f, 3.0f) + c1 * std::pow(t - 1.0f, 2.0f);
    }
    case UiEase::Bounce: {
        const float n = 7.5625f, d = 2.75f;
        if (t < 1.0f / d) return n * t * t;
        if (t < 2.0f / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
        if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
        t -= 2.625f / d;
        return n * t * t + 0.984375f;
    }
    case UiEase::Elastic:
        if (t <= 0.0f || t >= 1.0f) return t;
        return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * (2.0f * kPi / 3.0f)) + 1.0f;
    }
    return t;
}

UiTweenEffect uiTweenEffect(const UiTween& tween) {
    UiTweenEffect fx;
    if (!tween.enabled) return fx;
    for (const UiTweenTrack& tr : tween.tracks) {
        if (tr.state == 0) continue; // as designed
        float t = 1.0f;
        if (tr.state == 1) {
            const float local = std::max(0.0f, tr.time - tr.delay) / std::max(0.001f, tr.duration);
            if (tr.loop == UiTweenLoop::Loop) t = local - std::floor(local);
            else if (tr.loop == UiTweenLoop::PingPong) t = 1.0f - std::abs(std::fmod(local, 2.0f) - 1.0f);
            else t = std::min(local, 1.0f);
        }
        if (tr.reversed) t = 1.0f - t;
        const float e = uiEase(tr.ease, t);
        switch (tr.property) {
        case UiTweenProperty::Move: fx.offset += tr.from + (tr.to - tr.from) * e; break;
        case UiTweenProperty::Scale: {
            const vec2 sc = tr.from + (tr.to - tr.from) * e;
            fx.scale = {fx.scale.x * sc.x, fx.scale.y * sc.y};
            break;
        }
        case UiTweenProperty::Rotate: fx.angle += tr.fromAngle + (tr.toAngle - tr.fromAngle) * e; break;
        case UiTweenProperty::Fade: fx.alpha *= tr.fromAlpha + (tr.toAlpha - tr.fromAlpha) * e; break;
        case UiTweenProperty::Color: fx.tint = fx.tint * (tr.fromColor + (tr.toColor - tr.fromColor) * e); break;
        }
    }
    return fx;
}

void uiTweenPlay(UiTween& tween, bool reverse) {
    for (UiTweenTrack& tr : tween.tracks) {
        tr.time = 0.0f;
        tr.state = 1;
        tr.reversed = reverse;
    }
}

void uiTweenStop(UiTween& tween) {
    for (UiTweenTrack& tr : tween.tracks) {
        tr.time = 0.0f;
        tr.state = 0;
        tr.reversed = false;
    }
}

void updateUiTweens(Scene& scene, float dt, const std::vector<UiEvent>& events) {
    for (const EntityId e : uiObjects(scene)) {
        UiTween* tw = scene.get<UiTween>(e);
        if (!tw) continue;
        const bool shown = tw->enabled && scene.isActiveInHierarchy(e);
        if (tw->start == UiTweenStart::OnShow && shown && !tw->wasShown) uiTweenPlay(*tw);
        if (!shown && tw->start == UiTweenStart::OnShow) uiTweenStop(*tw); // shown again: plays again
        tw->wasShown = shown;
        if (tw->start == UiTweenStart::OnEvent)
            for (const UiEvent& ev : events)
                if (ev.element == e && uiEventKind(ev.kind) == tw->trigger) uiTweenPlay(*tw);
        if (!shown) continue;
        for (UiTweenTrack& tr : tw->tracks) {
            if (tr.state != 1) continue;
            tr.time += dt;
            if (tr.loop == UiTweenLoop::Once && tr.time >= tr.delay + tr.duration) tr.state = 2;
        }
    }
}

UiEventKind uiEventKind(UiEvent::Kind kind) {
    switch (kind) {
    case UiEvent::Kind::Click: return UiEventKind::Click;
    case UiEvent::Kind::ValueChanged: return UiEventKind::ValueChanged;
    case UiEvent::Kind::Submit: return UiEventKind::Submit;
    case UiEvent::Kind::Hover: return UiEventKind::Hover;
    case UiEvent::Kind::Press: return UiEventKind::Press;
    case UiEvent::Kind::Release: return UiEventKind::Release;
    case UiEvent::Kind::Focus: return UiEventKind::Focus;
    }
    return UiEventKind::Click;
}

const char* uiEventName(UiEventKind kind) {
    switch (kind) {
    case UiEventKind::Click: return "On Click";
    case UiEventKind::Hover: return "On Hover";
    case UiEventKind::Press: return "On Press";
    case UiEventKind::Release: return "On Release";
    case UiEventKind::Focus: return "On Focus";
    case UiEventKind::ValueChanged: return "On Value Changed";
    case UiEventKind::Submit: return "On Submit";
    }
    return "";
}

std::vector<UiResolvedCall> uiCallsFor(const Scene& scene, const UiEvent& event) {
    std::vector<UiResolvedCall> out;
    if (!scene.exists(event.element)) return out;
    const auto add = [&](const UiCall& c) {
        if (!c.method.empty()) out.push_back({scene.exists(c.target) ? EntityId(c.target) : event.element, c.method});
    };
    switch (event.kind) {
    case UiEvent::Kind::Click:
        if (const UiButton* b = scene.get<UiButton>(event.element)) add(b->onClick);
        break;
    case UiEvent::Kind::ValueChanged:
        if (const UiToggle* t = scene.get<UiToggle>(event.element)) add(t->onValueChanged);
        else if (const UiSlider* sl = scene.get<UiSlider>(event.element)) add(sl->onValueChanged);
        else if (const UiTextInput* ti = scene.get<UiTextInput>(event.element)) add(ti->onValueChanged);
        break;
    case UiEvent::Kind::Submit:
        if (const UiTextInput* ti = scene.get<UiTextInput>(event.element)) add(ti->onSubmit);
        break;
    default: break;
    }
    if (const UiEvents* handlers = scene.get<UiEvents>(event.element))
        for (const UiEventHandler& h : handlers->handlers)
            if (h.kind == uiEventKind(event.kind)) add(h.call);
    return out;
}

math::vec4 buttonTextColor(const UiButton& b, int state) {
    const vec4 c[5] = {b.normalText, b.hoverText, b.pressedText, b.focusedText, b.disabledText};
    return c[std::clamp(state, 0, 4)];
}

float buttonScale(const UiButton& b, int state) {
    const float s[5] = {b.normalScale, b.hoverScale, b.pressedScale, b.focusedScale, b.disabledScale};
    return s[std::clamp(state, 0, 4)];
}

const std::string& buttonSound(const UiButton& b, int state) {
    static const std::string none;
    return state == 1 ? b.hoverSound : state == 2 ? b.pressedSound : state == 3 ? b.focusedSound : none;
}

float sliderClamp(const UiSlider& s, float value) {
    const float lo = std::min(s.min, s.max), hi = std::max(s.min, s.max);
    value = std::clamp(value, lo, hi);
    if (s.wholeNumbers) value = std::clamp(std::round(value), std::ceil(lo), std::floor(hi));
    return value;
}

float sliderValueAt(const UiSlider& s, vec4 r, vec2 p) {
    float t = 0.0f;
    switch (s.direction) {
    case UiFillDirection::LeftToRight: t = r.z > 0.0f ? (p.x - r.x) / r.z : 0.0f; break;
    case UiFillDirection::RightToLeft: t = r.z > 0.0f ? 1.0f - (p.x - r.x) / r.z : 0.0f; break;
    case UiFillDirection::TopToBottom: t = r.w > 0.0f ? (p.y - r.y) / r.w : 0.0f; break;
    case UiFillDirection::BottomToTop: t = r.w > 0.0f ? 1.0f - (p.y - r.y) / r.w : 0.0f; break;
    }
    return sliderClamp(s, s.min + std::clamp(t, 0.0f, 1.0f) * (s.max - s.min));
}

namespace {
// Whether an element's rectangle, as it's shown, has `point` (screen pixels) in it.
bool shownAt(const UiRect& r, vec2 point) {
    const vec2 p = UiTurn{r.turned}.laidOut(point);
    return p.x >= r.screenRect.x && p.x < r.screenRect.x + r.screenRect.z && p.y >= r.screenRect.y && p.y < r.screenRect.y + r.screenRect.w;
}
} // namespace

vec4 uiClip(const Scene& scene, EntityId e) {
    vec4 clip{0, 0, -1, -1};
    for (EntityId at = scene.parent(e); at != kNoEntity && scene.exists(at); at = scene.parent(at)) {
        if (scene.has<UiScrollView>(at) && canvasOf(scene, at) != at)
            if (const UiRect* r = scene.get<UiRect>(at)) clip = intersectClip(clip, uiShownBounds(r->screenRect, {r->turned}));
        if (!scene.has<UiRect>(at)) break;
    }
    return clip;
}

bool uiShownThrough(const Scene& scene, EntityId e, vec2 point) {
    for (EntityId at = scene.parent(e); at != kNoEntity && scene.exists(at) && scene.has<UiRect>(at); at = scene.parent(at))
        if (scene.has<UiScrollView>(at) && canvasOf(scene, at) != at && !shownAt(*scene.get<UiRect>(at), point)) return false;
    return true;
}

bool hiddenByToggle(const Scene& scene, EntityId e) { return hiddenBy(scene, offCheckmarks(scene), e); }

int buttonState(const UiButton& b) {
    if (!b.enabled) return 4;
    if (b.pressed && b.hovered) return 2;
    if (b.hovered) return 1;
    if (b.focused) return 3;
    return 0;
}

std::vector<EntityId> uiDrawOrder(const Scene& scene) {
    const std::unordered_set<u64> off = offCheckmarks(scene);
    std::vector<std::pair<i32, std::vector<EntityId>>> canvases;
    std::unordered_map<u64, usize> index;
    for (const EntityId e : uiObjects(scene)) {
        if (!scene.has<UiRect>(e) && !scene.has<UiCanvas>(e)) continue;
        const EntityId c = canvasOf(scene, e);
        if (c == kNoEntity) continue;
        if (c == e) {
            const UiCanvas& cv = *scene.get<UiCanvas>(e);
            index[e.bits()] = canvases.size();
            canvases.push_back({cv.enabled ? cv.order : INT32_MIN, {}});
            continue;
        }
        if (scene.isActiveInHierarchy(e) && scene.has<UiRect>(e) && !hiddenBy(scene, off, e)) canvases[index.at(c.bits())].second.push_back(e);
    }
    std::stable_sort(canvases.begin(), canvases.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<EntityId> out;
    for (auto& [order, list] : canvases)
        if (order != INT32_MIN) out.insert(out.end(), list.begin(), list.end());
    return out;
}

namespace {

// What the keyboard and gamepad can focus, in draw order: enabled buttons not skipped.
std::vector<EntityId> selectables(const Scene& scene, const std::vector<EntityId>& order) {
    std::vector<EntityId> out;
    for (const EntityId e : order) {
        const UiButton* b = scene.get<UiButton>(e);
        const UiNavigation* n = scene.get<UiNavigation>(e);
        if (b && b->enabled && !(n && n->skip) && !scene.has<UiScrollbar>(e) && !onWorldCanvas(scene, e)) out.push_back(e);
    }
    return out;
}

vec2 center(const Scene& s, EntityId e) {
    return uiShownCenter(*s.get<UiRect>(e));
}

// The nearest selectable from `from` in direction `dir`: ahead of it, weighing sideways distance double.
EntityId nearest(const Scene& s, const std::vector<EntityId>& list, EntityId from, vec2 dir) {
    const vec2 c = center(s, from);
    EntityId best = kNoEntity;
    float bestScore = 1e30f;
    for (const EntityId e : list) {
        if (e == from) continue;
        const vec2 v = center(s, e) - c;
        const float along = v.x * dir.x + v.y * dir.y;
        if (along <= 0.5f) continue;
        const float score = along + 2.0f * std::abs(v.x * dir.y - v.y * dir.x);
        if (score < bestScore) {
            bestScore = score;
            best = e;
        }
    }
    return best;
}

void focus(Scene& scene, EntityId e) {
    scene.world().view<UiButton>().each([&](EntityId b, UiButton& button) { button.focused = b == e; });
}

} // namespace

UiFrame updateUiInput(Scene& scene, const UiInput& in) {
    AYANA_PROFILE_SCOPE_IN(Game, "UI input");
    UiFrame out;
    const std::vector<EntityId> order = uiDrawOrder(scene);
    // What's under the pointer: the topmost element that stops it.
    EntityId hit = kNoEntity;
    if (in.pointerInside)
        for (const EntityId e : order) {
            const UiImage* img = scene.get<UiImage>(e);
            const bool blocks = (img && img->enabled) || scene.has<UiButton>(e);
            // The pointer in this element's canvas's terms: the screen's, or through the camera for a world canvas
            // (3.27; without the camera, world UI isn't hit).
            vec2 ptr = in.pointer;
            if (const EntityId cvE = canvasOf(scene, e); cvE != kNoEntity)
                if (const UiCanvas* cv = scene.get<UiCanvas>(cvE); cv && isWorldCanvas(*cv)) {
                    if (!in.world.valid) continue;
                    const vec2 w{in.world.center.x + (in.pointer.x - in.world.screen.x * 0.5f) / in.world.pixelsPerUnit,
                                 in.world.center.y - (in.pointer.y - in.world.screen.y * 0.5f) / in.world.pixelsPerUnit};
                    const math::vec3 o = math::transformPoint(scene.worldMatrix(cvE), {0.0f, 0.0f, 0.0f});
                    ptr = {((w.x - o.x) * cv->pixelsPerUnit + cv->resolution.x * 0.5f) * kWorldUiScale,
                           (-(w.y - o.y) * cv->pixelsPerUnit + cv->resolution.y * 0.5f) * kWorldUiScale};
                }
            if (!blocks || !shownAt(*scene.get<UiRect>(e), ptr)) continue;
            if (!uiShownThrough(scene, e, ptr)) continue; // scrolled out of view
            hit = e;
        }
    out.pointerOverUi = hit != kNoEntity;
    // The button that takes it: the nearest one from there up.
    EntityId target = kNoEntity;
    for (EntityId e = hit; e != kNoEntity && scene.has<UiRect>(e); e = scene.parent(e))
        if (scene.has<UiButton>(e)) {
            target = e;
            break;
        }
    if (target != kNoEntity && !scene.get<UiButton>(target)->enabled) target = kNoEntity;

    // Scroll views (D-110): the one under the pointer is the nearest from what's hit up, else the topmost whose
    // rectangle has the pointer.
    EntityId scrollUnder = kNoEntity;
    for (EntityId e = hit; e != kNoEntity && scene.has<UiRect>(e); e = scene.parent(e))
        if (scene.has<UiScrollView>(e)) {
            scrollUnder = e;
            break;
        }
    if (scrollUnder == kNoEntity && in.pointerInside)
        for (const EntityId e : order)
            if (scene.has<UiScrollView>(e) && shownAt(*scene.get<UiRect>(e), in.pointer)) scrollUnder = e;
    const auto clampScroll = [](UiScrollView& sv) {
        sv.scroll = {std::clamp(sv.scroll.x, 0.0f, sv.maxScroll.x), std::clamp(sv.scroll.y, 0.0f, sv.maxScroll.y)};
    };
    // The pointer where an element would be without its turn: what's worked out from its rectangle uses this.
    const auto pointerOn = [&](EntityId e, vec2 p) {
        const UiRect* r = scene.get<UiRect>(e);
        return r ? UiTurn{r->turned}.laidOut(p) : p;
    };
    const auto scaleOf = [&](EntityId e) {
        const UiCanvas* c = scene.get<UiCanvas>(canvasOf(scene, e));
        return c && c->scale > 0.0f ? c->scale : 1.0f;
    };
    if (scrollUnder != kNoEntity && in.wheel != 0.0f) {
        UiScrollView& sv = *scene.get<UiScrollView>(scrollUnder);
        const float by = -in.wheel * sv.wheelSpeed;
        if (sv.vertical) sv.scroll.y += by;
        else if (sv.horizontal) sv.scroll.x += by;
        clampScroll(sv);
        out.usedWheel = true;
    }
    // Dragging: a press inside arms it (not on a slider, which drags itself); moving 8 pixels starts it, and the
    // press then no longer clicks.
    bool scrollDragging = false;
    for (const EntityId e : uiObjects(scene)) {
        UiScrollView* sv = scene.get<UiScrollView>(e);
        if (!sv) continue;
        if (in.pressed) {
            sv->armed = e == scrollUnder && !(target != kNoEntity && (scene.has<UiSlider>(target) || scene.has<UiScrollbar>(target)));
            sv->dragging = false;
            sv->dragPointer = in.pointer;
            sv->dragScroll = sv->scroll;
        }
        if (!in.down) sv->armed = sv->dragging = false;
        if (sv->armed && !sv->dragging) {
            const vec2 moved = pointerOn(e, in.pointer) - pointerOn(e, sv->dragPointer);
            const float along = (sv->horizontal ? std::abs(moved.x) : 0.0f) + (sv->vertical ? std::abs(moved.y) : 0.0f);
            if (along >= 8.0f) sv->dragging = true;
        }
        if (sv->dragging) {
            const vec2 moved = (pointerOn(e, in.pointer) - pointerOn(e, sv->dragPointer)) / scaleOf(e);
            if (sv->horizontal) sv->scroll.x = sv->dragScroll.x - moved.x;
            if (sv->vertical) sv->scroll.y = sv->dragScroll.y - moved.y;
            clampScroll(*sv);
            scrollDragging = true;
        }
    }

    bool anyPressed = false;
    std::vector<EntityId> clicked;
    std::vector<UiEvent> pointerEvents; // Hover, Press, Release (polish 3.17)
    scene.world().view<UiButton>().each([&](EntityId e, UiButton& b) {
        const bool wasHovered = b.hovered;
        b.hovered = e == target;
        if (b.hovered && !wasHovered && b.enabled) pointerEvents.push_back({UiEvent::Kind::Hover, e});
        if (in.pressed) {
            b.pressed = e == target;
            b.focused = false; // the mouse ends keyboard focus: Space in the game mustn't press a button
            if (b.pressed && b.enabled) pointerEvents.push_back({UiEvent::Kind::Press, e});
        }
        if (scrollDragging && b.pressed && !scene.has<UiSlider>(e) && !scene.has<UiScrollbar>(e))
            b.pressed = false; // the press became a scroll
        if (b.pressed && in.released && b.enabled) pointerEvents.push_back({UiEvent::Kind::Release, e});
        if (b.pressed && in.released) {
            if (b.hovered && b.enabled && scene.isActiveInHierarchy(e)) clicked.push_back(e);
            b.pressed = false;
            anyPressed = true;
        }
        if (b.pressed) anyPressed = true;
        if (!b.enabled || !scene.isActiveInHierarchy(e)) b.pressed = b.hovered = b.focused = false;
    });
    out.usedPointer = (in.pressed && hit != kNoEntity) || anyPressed || scrollDragging;

    // Sliders follow the pointer while pressed (D-109).
    std::vector<EntityId> changed;
    if (in.pointerInside)
        for (const EntityId e : uiObjects(scene)) {
            UiSlider* sl = scene.get<UiSlider>(e);
            const UiButton* b = scene.get<UiButton>(e);
            if (!sl || !b || !b->enabled || !b->pressed) continue;
            const float v = sliderValueAt(*sl, scene.get<UiRect>(e)->screenRect, pointerOn(e, in.pointer));
            if (v != sl->value) {
                sl->value = v;
                changed.push_back(e);
            }
        }

    // Scrollbars (3.22): pressing the handle drags it; pressing the track jumps the handle there and drags on.
    if (in.pointerInside)
        for (const EntityId e : uiObjects(scene)) {
            UiScrollbar* sb = scene.get<UiScrollbar>(e);
            const UiButton* b = scene.get<UiButton>(e);
            if (!sb) continue;
            if (!b || !b->pressed || !b->enabled) {
                sb->dragging = false;
                continue;
            }
            UiScrollView* sv = scene.exists(sb->scrollView) ? scene.get<UiScrollView>(sb->scrollView) : nullptr;
            const int axis = sb->direction == UiScrollbarDirection::Vertical ? 1 : 0;
            if (!sv || sv->maxScroll[axis] <= 0.0f) continue;
            const UiCanvas* cv = scene.get<UiCanvas>(canvasOf(scene, e));
            const float k = cv && cv->scale > 0.0f ? cv->scale : 1.0f;
            const vec4 track = scene.get<UiRect>(e)->rect;
            const vec2 h = scrollbarHandle(scene, *sb, track) * k; // screen pixels
            const float trackStart = (axis ? track.y : track.x) * k, trackLen = (axis ? track.w : track.z) * k;
            const float at = pointerOn(e, in.pointer)[axis];
            if (in.pressed) {
                sb->dragging = true;
                sb->grab = at >= h.x && at <= h.x + h.y ? at - h.x : h.y * 0.5f; // on the handle, or centre it there
            }
            if (sb->dragging) {
                const float t = trackLen > h.y ? std::clamp((at - sb->grab - trackStart) / (trackLen - h.y), 0.0f, 1.0f) : 0.0f;
                sv->scroll[axis] = t * sv->maxScroll[axis];
            }
        }

    // The on-screen keyboard (3.26): the scene's first, and whether a press landed on it.
    EntityId keyboardEntity = kNoEntity;
    for (const EntityId e : uiObjects(scene))
        if (const UiKeyboard* k = scene.get<UiKeyboard>(e); k && k->enabled) {
            keyboardEntity = e;
            break;
        }
    UiKeyboard* keyboard = keyboardEntity != kNoEntity ? scene.get<UiKeyboard>(keyboardEntity) : nullptr;
    const bool pressOnKeyboard = keyboard && keyboard->open && target != kNoEntity && scene.isDescendantOf(target, keyboardEntity);

    // Text inputs (D-111): a press on one starts editing it (placing the caret where it was pressed, once the font
    // is known when it's next drawn) and a press anywhere else ends it; dragging selects.
    EntityId editingNow = kNoEntity;
    for (const EntityId e : uiObjects(scene)) {
        UiTextInput* ti = scene.get<UiTextInput>(e);
        if (!ti) continue;
        const UiButton* b = scene.get<UiButton>(e);
        const vec2 pointer = pointerOn(scene.exists(ti->textElement) ? ti->textElement : e, in.pointer);
        if (in.pressed && !pressOnKeyboard) {
            const bool was = ti->editing;
            ti->editing = e == target;
            if (ti->editing) {
                ti->clickPending = true;
                ti->clickExtend = was && in.edit.shift;
                ti->clickX = pointer.x;
                ti->clickY = pointer.y;
                ti->blink = 0.0f;
            }
        } else if (ti->editing && b && b->pressed && in.down) {
            ti->clickPending = true; // dragging: the caret follows, the anchor stays
            ti->clickExtend = true;
            ti->clickX = pointer.x;
            ti->clickY = pointer.y;
        }
        if (!b || !b->enabled || !scene.isActiveInHierarchy(e)) ti->editing = false;
        if (ti->editing) editingNow = e;
    }
    // What navigation sees: while typing, only Tab (which ends it); the arrows, Enter and Space are the text's.
    UiInput keysIn = in;
    if (editingNow != kNoEntity) {
        UiTextInput& ti = *scene.get<UiTextInput>(editingNow);
        ti.blink += in.dt;
        // Enter: a new line in a multi-line field (Cmd/Ctrl+Enter submits there), else submits.
        UiInput::Edit k = in.edit;
        // Typed through the on-screen keyboard: the gamepad works the keys, so it neither submits nor stops here.
        const bool viaKeyboard = keyboard && keyboard->open && keyboard->target == editingNow;
        const bool submitNow = (k.padSubmit && !viaKeyboard) || (k.enter && (!ti.multiline || ti.password || k.command));
        if (k.enter && ti.multiline && !ti.password && !k.command) k.typed += "\n";
        if (editText(ti, k, out)) changed.push_back(editingNow);
        if (submitNow) {
            ti.editing = false;
            out.events.push_back({UiEvent::Kind::Submit, editingNow});
        }
        if (in.edit.escape || in.next || in.previous || (viaKeyboard && in.cancel)) ti.editing = false;
        if (!viaKeyboard) {
            keysIn.up = keysIn.downKey = keysIn.left = keysIn.right = keysIn.submit = false;
            keysIn.stick = {};
        }
        out.typing = true;
        out.usedKeys = true;
    }

    // Keyboard and gamepad (D-108).
    const std::vector<EntityId> list = selectables(scene, order);
    EntityId focusedBefore = kNoEntity;
    for (const EntityId e : list)
        if (scene.get<UiButton>(e)->focused) focusedBefore = e;
    EntityId focused = kNoEntity;
    for (const EntityId e : list)
        if (scene.get<UiButton>(e)->focused) focused = e;
    // A hidden canvas offers its first selected element again when it next shows (a menu opened twice).
    for (const EntityId e : uiObjects(scene))
        if (UiCanvas* c = scene.get<UiCanvas>(e); c && (!c->enabled || !scene.isActiveInHierarchy(e))) c->offeredFocus = false;
    if (focused == kNoEntity) {
        focus(scene, kNoEntity); // one that went away (hidden, disabled)
        // A canvas's first selected element, the topmost canvas first.
        std::vector<EntityId> canvases;
        for (const EntityId e : uiObjects(scene))
            if (const UiCanvas* c = scene.get<UiCanvas>(e); c && c->enabled && canvasOf(scene, e) == e && scene.isActiveInHierarchy(e))
                canvases.push_back(e);
        std::stable_sort(canvases.begin(), canvases.end(), [&](EntityId a, EntityId b) {
            return scene.get<UiCanvas>(a)->order > scene.get<UiCanvas>(b)->order;
        });
        for (const EntityId c : canvases) {
            const EntityId first = scene.get<UiCanvas>(c)->firstSelected;
            if (std::find(list.begin(), list.end(), first) != list.end() && !scene.get<UiButton>(first)->hovered) {
                // Shown the first time the canvas appears; after the mouse took it away, Tab or the D-pad brings it.
                UiCanvas& cv = *scene.get<UiCanvas>(c);
                if (!cv.offeredFocus) {
                    cv.offeredFocus = true;
                    focused = first;
                }
                break;
            }
        }
        if (focused == kNoEntity && !list.empty() && (keysIn.next || keysIn.previous || keysIn.up || keysIn.downKey || keysIn.left || keysIn.right) &&
            !keysIn.pressed) {
            // Tab or a direction with nothing focused: the topmost canvas's first selectable.
            const EntityId topCanvas = canvasOf(scene, list.back());
            for (const EntityId e : list)
                if (canvasOf(scene, e) == topCanvas) {
                    focused = e;
                    break;
                }
            out.usedKeys = true;
        }
        if (focused != kNoEntity) {
            focus(scene, focused);
            out.usedKeys = true; // from now on the navigation keys are the menu's
        }
    } else {
        // Moving.
        const UiNavigation* nav = scene.get<UiNavigation>(focused);
        EntityId to = kNoEntity;
        bool up = keysIn.up, down = keysIn.downKey, left = keysIn.left, right = keysIn.right;
        if (UiSlider* sl = scene.get<UiSlider>(focused); sl && scene.get<UiButton>(focused)->enabled) {
            // The arrows along the slider step it instead of moving away.
            int dir = 0;
            switch (sl->direction) {
            case UiFillDirection::LeftToRight: dir = (right ? 1 : 0) - (left ? 1 : 0); left = right = false; break;
            case UiFillDirection::RightToLeft: dir = (left ? 1 : 0) - (right ? 1 : 0); left = right = false; break;
            case UiFillDirection::TopToBottom: dir = (down ? 1 : 0) - (up ? 1 : 0); up = down = false; break;
            case UiFillDirection::BottomToTop: dir = (up ? 1 : 0) - (down ? 1 : 0); up = down = false; break;
            }
            const float step = sl->step > 0.0f ? sl->step : sl->wholeNumbers ? 1.0f : std::abs(sl->max - sl->min) * 0.1f;
            const float sign = sl->max >= sl->min ? 1.0f : -1.0f;
            if (dir != 0) {
                const float v = sliderClamp(*sl, sl->value + static_cast<float>(dir) * step * sign);
                if (v != sl->value) {
                    sl->value = v;
                    changed.push_back(focused);
                }
            }
        }
        const auto way = [&](bool pressed, ecs::Entity explicitTo, vec2 dir) {
            if (!pressed || to != kNoEntity) return;
            const bool named = explicitTo != ecs::Entity{} && std::find(list.begin(), list.end(), explicitTo) != list.end();
            to = named ? explicitTo : nav && nav->explicitOnly ? kNoEntity : nearest(scene, list, focused, dir);
        };
        way(up, nav ? nav->up : ecs::Entity{}, {0, -1});
        way(down, nav ? nav->down : ecs::Entity{}, {0, 1});
        way(left, nav ? nav->left : ecs::Entity{}, {-1, 0});
        way(right, nav ? nav->right : ecs::Entity{}, {1, 0});
        if (to == kNoEntity && (keysIn.next || keysIn.previous)) { // Tab: the next in draw order, around
            const auto at = std::find(list.begin(), list.end(), focused) - list.begin();
            const auto n = static_cast<std::ptrdiff_t>(list.size());
            to = list[static_cast<usize>(((at + (keysIn.next ? 1 : -1)) % n + n) % n)];
        }
        if (to != kNoEntity) {
            focus(scene, to);
            focused = to;
        }
        if (keysIn.submit) {
            clicked.push_back(focused);
            if (UiTextInput* ti = scene.get<UiTextInput>(focused); ti && !ti->editing) {
                ti->editing = true; // Enter on a focused field: type at its end
                ti->caret = ti->anchor = static_cast<i32>(codepoints(ti->text).size());
                ti->blink = 0.0f;
                out.typing = true;
                // A gamepad has no letters: the on-screen keyboard, its first key focused (3.26).
                if (keyboard && keysIn.edit.padSubmit) {
                    keyboard->open = true;
                    keyboard->target = focused;
                    keyboard->shift = false;
                    scene.info(keyboardEntity).active = true;
                    for (const EntityId k : uiObjects(scene))
                        if (scene.has<UiKeyboardKey>(k) && scene.has<UiButton>(k) && scene.isDescendantOf(k, keyboardEntity)) {
                            focus(scene, k);
                            focused = k;
                            break;
                        }
                }
            }
        }
        out.usedKeys = true; // a menu has the focus: the navigation keys are its
    }

    // The right stick scrolls the scroll view holding the focus, else the one under the pointer; the focus is kept
    // in view (D-110).
    const UiInput& stickIn = keysIn;
    EntityId focusNow = kNoEntity;
    for (const EntityId e : list)
        if (scene.get<UiButton>(e)->focused) focusNow = e;
    if (stickIn.stick.x != 0.0f || stickIn.stick.y != 0.0f) {
        EntityId sv = kNoEntity;
        for (EntityId at = focusNow != kNoEntity ? scene.parent(focusNow) : kNoEntity; at != kNoEntity && scene.has<UiRect>(at);
             at = scene.parent(at))
            if (scene.has<UiScrollView>(at)) {
                sv = at;
                break;
            }
        if (sv == kNoEntity) sv = scrollUnder;
        if (sv != kNoEntity) {
            UiScrollView& v = *scene.get<UiScrollView>(sv);
            const float speed = v.wheelSpeed * 0.25f; // per frame at full tilt
            if (v.horizontal) v.scroll.x += stickIn.stick.x * speed;
            if (v.vertical) v.scroll.y += stickIn.stick.y * speed;
            clampScroll(v);
        }
    }
    if (focusNow != kNoEntity && focusNow != focusedBefore)
        for (EntityId at = scene.parent(focusNow); at != kNoEntity && scene.has<UiRect>(at); at = scene.parent(at)) {
            UiScrollView* sv = scene.get<UiScrollView>(at);
            if (!sv || !sv->followFocus || !scene.exists(sv->content)) continue;
            // In canvas units, as of the last layout: the element against the view, moved by the difference.
            const vec4 view = scene.get<UiRect>(at)->rect, el = scene.get<UiRect>(focusNow)->rect;
            const float margin = 8.0f;
            if (sv->vertical) {
                if (el.y < view.y + margin) sv->scroll.y -= view.y + margin - el.y;
                else if (el.y + el.w > view.y + view.w - margin) sv->scroll.y += el.y + el.w - (view.y + view.w - margin);
            }
            if (sv->horizontal) {
                if (el.x < view.x + margin) sv->scroll.x -= view.x + margin - el.x;
                else if (el.x + el.z > view.x + view.z - margin) sv->scroll.x += el.x + el.z - (view.x + view.z - margin);
            }
            clampScroll(*sv);
        }

    // Each button's scale moves to its state's over Scale Time; entering a state plays its sound (polish 3.16).
    for (const EntityId e : uiObjects(scene)) {
        UiButton* b = scene.get<UiButton>(e);
        if (!b) continue;
        const int state = buttonState(*b);
        const float goal = buttonScale(*b, state);
        if (goal != b->scaleTo) {
            b->scaleFrom = b->scaleNow;
            b->scaleTo = goal;
            b->scaleT = 0.0f;
        }
        b->scaleT = b->scaleTime > 0.0f ? std::min(1.0f, b->scaleT + in.dt / b->scaleTime) : 1.0f;
        const float t = b->scaleT * b->scaleT * (3.0f - 2.0f * b->scaleT); // eased
        b->scaleNow = b->scaleFrom + (b->scaleTo - b->scaleFrom) * t;
        if (state != b->lastState) {
            if (const std::string& sound = buttonSound(*b, state); !sound.empty() && scene.isActiveInHierarchy(e))
                out.sounds.push_back(sound);
            b->lastState = state;
        }
    }

    // Hierarchy order, so a run repeats exactly.
    std::vector<EntityId> all = uiObjects(scene);
    std::sort(clicked.begin(), clicked.end(), [&](EntityId a, EntityId b) {
        return std::find(all.begin(), all.end(), a) < std::find(all.begin(), all.end(), b);
    });
    // Hover, Press, Release and Focus only for elements that listen to them (a UI Events handler of the kind).
    const auto listens = [&](EntityId e, UiEvent::Kind kind) {
        if (const UiTween* tw = scene.get<UiTween>(e); tw && tw->start == UiTweenStart::OnEvent && tw->trigger == uiEventKind(kind))
            return true; // a tween plays on it (3.25)
        if (const UiEvents* h = scene.get<UiEvents>(e))
            for (const UiEventHandler& handler : h->handlers)
                if (handler.kind == uiEventKind(kind)) return true;
        return false;
    };
    std::erase_if(pointerEvents, [&](const UiEvent& ev) { return !listens(ev.element, ev.kind); });
    std::stable_sort(pointerEvents.begin(), pointerEvents.end(), [&](const UiEvent& a, const UiEvent& b) {
        return std::find(all.begin(), all.end(), a.element) < std::find(all.begin(), all.end(), b.element);
    });
    out.events.insert(out.events.end(), pointerEvents.begin(), pointerEvents.end());
    if (focusNow != kNoEntity && focusNow != focusedBefore && scene.exists(focusNow) && listens(focusNow, UiEvent::Kind::Focus))
        out.events.push_back({UiEvent::Kind::Focus, focusNow});
    for (const EntityId e : clicked) out.events.push_back({UiEvent::Kind::Click, e});

    // Toggles flip when clicked; in a group, turning one on turns the others off (D-109).
    for (const EntityId e : clicked) {
        UiToggle* t = scene.get<UiToggle>(e);
        if (!t) continue;
        const bool grouped = t->group != ecs::Entity{};
        if (grouped && t->isOn) continue; // a radio button stays on
        t->isOn = !t->isOn;
        changed.push_back(e);
        if (grouped && t->isOn)
            for (const EntityId o : all)
                if (UiToggle* other = scene.get<UiToggle>(o); other && o != e && other->group == t->group && other->isOn) {
                    other->isOn = false;
                    changed.push_back(o);
                }
    }
    // The on-screen keyboard's keys type into its field (3.26); it closes when the field stops editing.
    if (keyboard && keyboard->open) {
        const EntityId field = keyboard->target;
        UiTextInput* ti = scene.exists(field) ? scene.get<UiTextInput>(field) : nullptr;
        for (const EntityId e : clicked) {
            const UiKeyboardKey* key = scene.get<UiKeyboardKey>(e);
            if (!key || !ti || !ti->editing) continue;
            UiInput::Edit k;
            switch (key->action) {
            case UiKeyAction::Character: {
                std::string typed = key->text;
                if (keyboard->shift)
                    for (char& ch : typed) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                k.typed = typed;
                keyboard->shift = false; // for one character, as phones do
                break;
            }
            case UiKeyAction::Backspace: k.backspace = true; break;
            case UiKeyAction::Space: k.typed = " "; break;
            case UiKeyAction::Shift: keyboard->shift = !keyboard->shift; break;
            case UiKeyAction::Enter:
                if (ti->multiline && !ti->password) k.typed = "\n";
                else ti->editing = false;
                break;
            case UiKeyAction::Done: ti->editing = false; break;
            }
            if (editText(*ti, k, out)) changed.push_back(field);
            if (!ti->editing) out.events.push_back({UiEvent::Kind::Submit, field});
        }
        if (!ti || !ti->editing) {
            keyboard->open = false;
            keyboard->target = scene::kNoEntity;
            scene.info(keyboardEntity).active = false;
            if (ti && scene.has<UiButton>(field)) focus(scene, field); // back to the field
        }
    }
    for (const EntityId e : changed) out.events.push_back({UiEvent::Kind::ValueChanged, e});
    updateUiTweens(scene, in.dt, out.events); // 3.25
    return out;
}

void readUiKeys(const platform::InputState& input, UiPadMemory& memory, UiInput& out) {
    using platform::GamepadAxis;
    using platform::GamepadButton;
    using platform::Key;
    const bool shift = input.keyDown(Key::LeftShift) || input.keyDown(Key::RightShift);
    out.up |= input.keyPressed(Key::Up);
    out.downKey |= input.keyPressed(Key::Down);
    out.left |= input.keyPressed(Key::Left);
    out.right |= input.keyPressed(Key::Right);
    out.next |= input.keyPressed(Key::Tab) && !shift;
    out.previous |= input.keyPressed(Key::Tab) && shift;
    out.submit |= input.keyPressed(Key::Enter) || input.keyPressed(Key::Space);
    // The gamepad reports what's held: a press is held now and not last frame.
    const float lx = input.gamepadAxis(GamepadAxis::LeftX), ly = input.gamepadAxis(GamepadAxis::LeftY);
    const bool up = input.gamepadDown(GamepadButton::DpadUp) || ly < -0.6f;
    const bool down = input.gamepadDown(GamepadButton::DpadDown) || ly > 0.6f;
    const bool left = input.gamepadDown(GamepadButton::DpadLeft) || lx < -0.6f;
    const bool right = input.gamepadDown(GamepadButton::DpadRight) || lx > 0.6f;
    const bool submit = input.gamepadDown(GamepadButton::South);
    out.up |= up && !memory.up;
    out.downKey |= down && !memory.down;
    out.left |= left && !memory.left;
    out.right |= right && !memory.right;
    out.submit |= submit && !memory.submit;
    const bool padSubmit = submit && !memory.submit;
    const bool cancel = input.gamepadDown(GamepadButton::East);
    out.cancel |= cancel && !memory.cancel;
    memory = {up, down, left, right, submit, cancel};
    out.wheel += input.wheelY();
    // Editing text (D-111), with key repeat. Cmd (macOS) or Ctrl with A, C, X, V; Cmd+arrows go to the ends.
    const bool super = input.keyDown(Key::LeftSuper) || input.keyDown(Key::RightSuper);
    const bool ctrl = input.keyDown(Key::LeftCtrl) || input.keyDown(Key::RightCtrl);
    const bool alt = input.keyDown(Key::LeftAlt) || input.keyDown(Key::RightAlt);
    const bool command = super || ctrl;
    UiInput::Edit& e = out.edit;
    e.typed += input.text();
    e.shift |= shift;
    e.word |= alt || (ctrl && !super);
    e.left |= input.keyTyped(Key::Left) && !super;
    e.right |= input.keyTyped(Key::Right) && !super;
    e.home |= input.keyTyped(Key::Home) || (super && input.keyTyped(Key::Left));
    e.end |= input.keyTyped(Key::End) || (super && input.keyTyped(Key::Right));
    e.up |= input.keyTyped(Key::Up) && !super;
    e.down |= input.keyTyped(Key::Down) && !super;
    e.docStart |= (super && input.keyTyped(Key::Up)) || (ctrl && !super && input.keyTyped(Key::Home));
    e.docEnd |= (super && input.keyTyped(Key::Down)) || (ctrl && !super && input.keyTyped(Key::End));
    e.command |= command;
    e.backspace |= input.keyTyped(Key::Backspace);
    e.del |= input.keyTyped(Key::Delete);
    e.selectAll |= command && input.keyPressed(Key::A);
    e.copy |= command && input.keyPressed(Key::C);
    e.cut |= command && input.keyPressed(Key::X);
    e.paste |= command && input.keyTyped(Key::V);
    e.enter |= input.keyPressed(Key::Enter);
    e.padSubmit |= padSubmit;
    e.escape |= input.keyPressed(Key::Escape);
    e.undo |= command && input.keyTyped(Key::Z) && !shift;
    e.redo |= (command && input.keyTyped(Key::Z) && shift) || (ctrl && !super && input.keyTyped(Key::Y));
    // The right stick scrolls (D-110), past a dead zone.
    const float rx = input.gamepadAxis(GamepadAxis::RightX), ry = input.gamepadAxis(GamepadAxis::RightY);
    if (std::abs(rx) > 0.2f) out.stick.x += rx;
    if (std::abs(ry) > 0.2f) out.stick.y += ry;
}

void consumeUiKeys(platform::InputState& input, bool typing) {
    using platform::Key;
    if (typing) input.consumeKeys(); // every key and the typed text are the field's
    for (const Key k : {Key::Up, Key::Down, Key::Left, Key::Right, Key::Tab, Key::Enter, Key::Space}) input.consumeKey(k);
    input.consumeGamepad();
}

std::vector<EntityId> uiSelectables(const Scene& scene) { return selectables(scene, uiDrawOrder(scene)); }

EntityId uiNavigateFrom(const Scene& scene, EntityId from, int direction) {
    const std::vector<EntityId> list = uiSelectables(scene);
    if (std::find(list.begin(), list.end(), from) == list.end()) return kNoEntity;
    if (const UiNavigation* nav = scene.get<UiNavigation>(from)) {
        const ecs::Entity explicitTo = direction == 0 ? nav->up : direction == 1 ? nav->down : direction == 2 ? nav->left : nav->right;
        if (explicitTo != ecs::Entity{} && std::find(list.begin(), list.end(), explicitTo) != list.end()) return explicitTo;
        if (nav->explicitOnly) return kNoEntity;
    }
    static constexpr vec2 kDirs[4] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    return nearest(scene, list, from, kDirs[std::clamp(direction, 0, 3)]);
}

bool drivenByLayout(const Scene& scene, EntityId e) {
    const EntityId parent = scene.parent(e);
    if (parent == kNoEntity || !scene.has<UiRect>(e)) return false;
    const UiLayout* l = scene.get<UiLayout>(parent);
    return l && l->enabled && canvasOf(scene, e) != e;
}

EntityId canvasOf(const Scene& scene, EntityId e) {
    EntityId found = kNoEntity;
    for (EntityId at = e; at != kNoEntity; at = scene.parent(at)) {
        if (scene.has<UiCanvas>(at)) found = at; // the outermost: a canvas inside UI is an element
        else if (!scene.has<UiRect>(at)) break;
    }
    return found;
}

vec4 parentRect(const Scene& scene, EntityId e) {
    const EntityId parent = scene.parent(e);
    if (parent == kNoEntity) return {};
    if (const UiRect* r = scene.get<UiRect>(parent); r && canvasOf(scene, parent) != parent) return r->rect;
    if (const UiCanvas* c = scene.get<UiCanvas>(parent)) return {0.0f, 0.0f, c->area.x, c->area.y};
    if (const UiRect* r = scene.get<UiRect>(parent)) return r->rect;
    return {};
}

vec2 uiPivotPoint(const UiRect& r, vec4 parent) {
    const vec4 at = layoutRect(r, parent);
    return {at.x + at.z * r.pivot.x, at.y + at.w * r.pivot.y};
}

void uiKeepShown(UiRect& r, vec4 parent, vec2 pivotWas) {
    if (r.rotation == 0.0f) return;
    const vec2 moved = pivotWas - uiPivotPoint(r, parent);
    r.position += moved - UiTurn::about({0.0f, 0.0f}, r.rotation).shown(moved);
}

void setAnchors(UiRect& r, vec4 parent, vec2 anchorMin, vec2 anchorMax, vec2 pivot) {
    const vec4 now = layoutRect(r, parent);
    const vec2 pivotWas = uiPivotPoint(r, parent);
    r.anchorMin = anchorMin;
    r.anchorMax = anchorMax;
    r.pivot = pivot;
    for (int axis = 0; axis < 2; ++axis) {
        const float origin = axis == 0 ? parent.x : parent.y, extent = axis == 0 ? parent.z : parent.w;
        const float start = axis == 0 ? now.x : now.y, width = axis == 0 ? now.z : now.w;
        const float a0 = origin + extent * anchorMin[axis], a1 = origin + extent * anchorMax[axis];
        if (std::abs(anchorMax[axis] - anchorMin[axis]) > 1e-6f) {
            r.size[axis] = width - (a1 - a0);
            r.position[axis] = start + width * pivot[axis] - (a0 + (a1 - a0) * pivot[axis]);
        } else {
            r.size[axis] = width;
            r.position[axis] = start + width * pivot[axis] - a0;
        }
    }
    uiKeepShown(r, parent, pivotWas);
}

std::span<const AnchorPreset> anchorPresets() {
    static constexpr AnchorPreset kPresets[] = {
        {"Top Left", {0, 0}, {0, 0}, {0, 0}},          {"Top", {.5f, 0}, {.5f, 0}, {.5f, 0}},
        {"Top Right", {1, 0}, {1, 0}, {1, 0}},         {"Left", {0, .5f}, {0, .5f}, {0, .5f}},
        {"Center", {.5f, .5f}, {.5f, .5f}, {.5f, .5f}}, {"Right", {1, .5f}, {1, .5f}, {1, .5f}},
        {"Bottom Left", {0, 1}, {0, 1}, {0, 1}},       {"Bottom", {.5f, 1}, {.5f, 1}, {.5f, 1}},
        {"Bottom Right", {1, 1}, {1, 1}, {1, 1}},      {"Stretch Top", {0, 0}, {1, 0}, {.5f, 0}},
        {"Stretch Middle", {0, .5f}, {1, .5f}, {.5f, .5f}}, {"Stretch Bottom", {0, 1}, {1, 1}, {.5f, 1}},
        {"Stretch Left", {0, 0}, {0, 1}, {0, .5f}},    {"Stretch Center", {.5f, 0}, {.5f, 1}, {.5f, .5f}},
        {"Stretch Right", {1, 0}, {1, 1}, {1, .5f}},   {"Stretch All", {0, 0}, {1, 1}, {.5f, .5f}},
    };
    return kPresets;
}

const AnchorPreset* matchingPreset(const UiRect& r) {
    for (const AnchorPreset& p : anchorPresets())
        if (p.min == r.anchorMin && p.max == r.anchorMax) return &p;
    return nullptr;
}

namespace {
void updateUiImpl(Scene& scene, vec2 screen, render::RenderWorld* out, render::TextureCache* textures,
                  render::FontCache* fonts, EntityId only, int forceState, bool worldOnly);
} // namespace

void updateUi(Scene& scene, vec2 screen, render::RenderWorld* out, render::TextureCache* textures,
              render::FontCache* fonts, EntityId only, int forceState) {
    const ProfileScope profile("UI layout", out ? ProfileGroup::Render : ProfileGroup::Game);
    updateUiImpl(scene, screen, out, textures, fonts, only, forceState, false);
}

namespace {
void drawCaptions(render::RenderWorld& out, vec2 screen, render::TextureCache* textures, render::FontCache* fonts) {
    const Accessibility& a = accessibility();
    if (!a.captions || a.shown.empty() || !fonts || screen.x <= 0.0f || screen.y <= 0.0f) return;
    render::FontCache::Entry* font = fonts->defaultFont();
    const render::CachedTexture* white = textures ? textures->white() : nullptr;
    if (!font) {
        static bool said = false;
        if (!std::exchange(said, true)) log::warn("Captions need a font: add one to the project (the Inspector's font field of a UI Text can)");
        return;
    }
    Drawer draw{out, textures, fonts};
    const float unit = std::min(screen.y, screen.x * 0.75f) / 1080.0f; // a phone held upright has less room across
    UiText t;
    t.size = 42.0f * a.textScale;
    t.color = {1.0f, 1.0f, 1.0f, 1.0f};
    t.align = render::TextAlign::Center;
    t.verticalAlign = render::TextVAlign::Middle;
    t.wrap = true;
    t.overflow = UiTextOverflow::Visible;
    // From the bottom up, the newest at the bottom.
    float bottom = screen.y * 0.93f;
    for (usize i = a.shown.size(); i-- > 0;) {
        const Caption& c = a.shown[i];
        t.text = c.speaker.empty() ? c.text : c.speaker + ": " + c.text;
        render::TextStyle style;
        style.size = std::round(std::max(1.0f, t.size * unit));
        style.align = t.align;
        style.lineSpacing = t.lineSpacing;
        style.wrap = true;
        const float widest = screen.x * 0.8f;
        const vec2 size = render::FontCache::layout(fonts->fontsFor(*font, t.text), t.text, style, {widest, 0.0f}).size;
        const vec2 pad{std::round(style.size * 0.5f), std::round(style.size * 0.25f)};
        const vec4 text{std::round((screen.x - widest) * 0.5f), std::round(bottom - pad.y - size.y), widest, std::ceil(size.y)};
        if (text.y < 0.0f) break;
        draw.quad(white ? white->texture : rhi::TextureHandle{}, {std::round((screen.x - size.x) * 0.5f) - pad.x, text.y - pad.y, std::ceil(size.x) + 2.0f * pad.x, text.w + 2.0f * pad.y}, {0, 0, 1, 1},
                  {0.0f, 0.0f, 0.0f, std::clamp(a.captionBackground, 0.0f, 1.0f)}, render::SpriteFilter::Nearest);
        draw.drawText(t, text, unit);
        bottom = text.y - pad.y;
    }
}
} // namespace

void drawAccessibility(render::RenderWorld& out, vec2 screen, render::TextureCache* textures, render::FontCache* fonts, ColorVision seenAs) {
    const Accessibility& a = accessibility();
    drawCaptions(out, screen, textures, fonts);
    out.colorFilter.reset();
    if ((a.vision != ColorVision::Normal && a.visionAmount > 0.0f) || seenAs != ColorVision::Normal) out.colorFilter = after(seenWith(seenAs), helping(a.vision, a.visionAmount));
}

void drawWorldUi(Scene& scene, render::RenderWorld& out, render::TextureCache* textures, render::FontCache* fonts) {
    updateUiImpl(scene, {1.0f, 1.0f}, &out, textures, fonts, kNoEntity, -1, true);
}

namespace {
void updateUiImpl(Scene& scene, vec2 screen, render::RenderWorld* out, render::TextureCache* textures,
                  render::FontCache* fonts, EntityId only, int forceState, bool worldOnly) {
    if (screen.x <= 0.0f || screen.y <= 0.0f) return;
    // Each element's canvas: its rectangle in canvas units and the canvas's scale, parents first.
    struct Placed {
        vec4 rect;
        float scale;
        EntityId canvas;
        Clip clip = {}; // screen pixels
        UiTurn turn = {};
    };
    const bool still = only == kNoEntity && accessibility().reduceMotion;
    std::unordered_map<u64, Placed> placed;
    std::vector<std::pair<i32, std::vector<EntityId>>> canvases; // order, its elements in Hierarchy order
    std::unordered_map<u64, usize> canvasIndex;
    std::vector<EntityId> canvasOwners; // each entry of `canvases`: its canvas
    std::unordered_map<u64, vec4> driven; // children placed by their parent's layout
    const ValueShows shows = valueShows(scene);
    std::unordered_map<u64, EntityId> inputs; // text element -> its text input (D-111)
    for (const EntityId e : uiObjects(scene))
        if (const UiTextInput* ti = scene.get<UiTextInput>(e)) inputs[(scene.exists(ti->textElement) ? ti->textElement : e).bits()] = e;
    std::unordered_map<u64, EntityId> scrollHandles; // scrollbar handle -> its scrollbar (3.22)
    for (const EntityId e : uiObjects(scene))
        if (const UiScrollbar* sb = scene.get<UiScrollbar>(e); sb && scene.exists(sb->handle) && sb->handle != e)
            scrollHandles[sb->handle.bits()] = e;
    std::unordered_map<u64, EntityId> scrolled; // content -> its scroll view (D-110)
    for (const EntityId e : uiObjects(scene))
        if (const UiScrollView* sv = scene.get<UiScrollView>(e); sv && scene.exists(sv->content) && sv->content != e)
            scrolled[sv->content.bits()] = e;
    vec4 picture{0.0f, 0.0f, screen.x, screen.y}; // the game camera's, with a fixed resolution (D-458); the designer shows a canvas alone
    if (only == kNoEntity && !worldOnly)
        if (const Scene::ScreenPart part = scene.screenPartOf(scene.mainCamera()); part.resolution.x > 0.0f) picture = part.pixels(screen);
    // The active children with a rect, and their own sizes: what a layout places.
    const auto laidOut = [&](EntityId container, std::vector<EntityId>& kids, std::vector<vec2>& sizes) {
        for (const EntityId k : scene.children(container))
            if (scene.has<UiRect>(k) && scene.info(k).active) {
                kids.push_back(k);
                sizes.push_back(ownSize(scene, k));
            }
    };
    for (const EntityId e : uiObjects(scene)) {
        const EntityId parent = scene.parent(e);
        const auto up = parent != kNoEntity ? placed.find(parent.bits()) : placed.end();
        UiCanvas* canvas = scene.get<UiCanvas>(e);
        if (canvas && up == placed.end()) { // a root canvas (one inside a UI is just its parent's area)
            // In the world (3.27): its own resolution, at a fixed scale; the designer shows it like a screen.
            const bool world = isWorldCanvas(*canvas) && only == kNoEntity;
            if (worldOnly && !world) continue;
            const vec4 on = canvas->insideBars ? picture : vec4{0.0f, 0.0f, screen.x, screen.y};
            canvas->scale = world ? kWorldUiScale : canvasScale(*canvas, {on.z, on.w}) * (only == kNoEntity ? accessibility().uiScale : 1.0f);
            const vec4 rect = world ? vec4{0.0f, 0.0f, canvas->resolution.x, canvas->resolution.y} : scaled(on, 1.0f / canvas->scale);
            canvas->area = {rect.z, rect.w};
            placed[e.bits()] = {rect, canvas->scale, e};
            if (UiRect* r = scene.get<UiRect>(e)) {
                r->rect = rect;
                r->screenRect = scaled(rect, canvas->scale);
                r->turned = UiTurn{}.v; // a canvas is the screen: it isn't turned
            }
            canvasIndex[e.bits()] = canvases.size();
            canvases.push_back({canvas->order, {}});
            canvasOwners.push_back(e);
            // Marked: drawn nowhere (switched off, or not the one asked for).
            if (!canvas->enabled || (only != kNoEntity && only != e)) canvases.back().first = INT32_MIN;
            if (const UiLayout* layout = scene.get<UiLayout>(e); layout && layout->enabled) {
                std::vector<EntityId> kids;
                std::vector<vec2> sizes;
                laidOut(e, kids, sizes);
                const std::vector<vec4> rects = layoutChildren(*layout, rect, sizes);
                for (usize i = 0; i < kids.size(); ++i) driven[kids[i].bits()] = rects[i];
            }
            continue;
        }
        UiRect* r = scene.get<UiRect>(e);
        if (!r || up == placed.end()) continue;
        const Placed& p = up->second;
        const UiLayout* layout = scene.get<UiLayout>(e);
        if (layout && !layout->enabled) layout = nullptr;
        std::vector<EntityId> kids;
        std::vector<vec2> sizes;
        if (layout) laidOut(e, kids, sizes);
        if (const auto d = driven.find(e.bits()); d != driven.end()) {
            r->rect = d->second;
        } else if (layout && layout->fitContent) {
            // Its content's size on the axes its anchors don't stretch.
            UiRect fitted = *r;
            const vec2 content = layoutContentSize(*layout, sizes);
            for (int axis = 0; axis < 2; ++axis)
                if (std::abs(r->anchorMax[axis] - r->anchorMin[axis]) <= 1e-6f && fitsAxis(*layout, axis))
                    fitted.size[axis] = content[axis];
            r->rect = layoutRect(fitted, p.rect);
        } else {
            r->rect = layoutRect(*r, p.rect);
        }
        // Value displays (D-109): a fill that isn't a Filled image is shortened; a handle goes to the value.
        if (const auto f = shows.fills.find(e.bits()); f != shows.fills.end()) {
            const UiImage* img = scene.get<UiImage>(e);
            if (!img || img->mode != UiImageMode::Filled) r->rect = cut(r->rect, f->second.t, f->second.direction);
        }
        if (const auto h = shows.handles.find(e.bits()); h != shows.handles.end()) {
            const auto sp = placed.find(h->second.slider.bits());
            const vec4 sr = sp != placed.end() ? sp->second.rect : scene.get<UiRect>(h->second.slider) ? scene.get<UiRect>(h->second.slider)->rect : r->rect;
            const float t = h->second.t;
            switch (h->second.direction) {
            case UiFillDirection::LeftToRight: r->rect.x = sr.x + sr.z * t - r->rect.z * 0.5f; break;
            case UiFillDirection::RightToLeft: r->rect.x = sr.x + sr.z * (1.0f - t) - r->rect.z * 0.5f; break;
            case UiFillDirection::TopToBottom: r->rect.y = sr.y + sr.w * t - r->rect.w * 0.5f; break;
            case UiFillDirection::BottomToTop: r->rect.y = sr.y + sr.w * (1.0f - t) - r->rect.w * 0.5f; break;
            }
        }
        // A scrollbar's handle (3.22): along the track, sized to how much is visible.
        if (const auto sh = scrollHandles.find(e.bits()); sh != scrollHandles.end()) {
            const UiScrollbar& sb = *scene.get<UiScrollbar>(sh->second);
            const auto tp = placed.find(sh->second.bits());
            const vec4 track = tp != placed.end() ? tp->second.rect : p.rect;
            const vec2 h = scrollbarHandle(scene, sb, track);
            if (sb.direction == UiScrollbarDirection::Vertical) {
                r->rect.y = h.x;
                r->rect.w = h.y;
            } else {
                r->rect.x = h.x;
                r->rect.z = h.y;
            }
        }
        // Scrolled content (D-110): moved by the scroll view's offset, kept within what there is to see.
        if (const auto sc = scrolled.find(e.bits()); sc != scrolled.end()) {
            UiScrollView& sv = *scene.get<UiScrollView>(sc->second);
            const auto vp = placed.find(sc->second.bits());
            const vec4 view = vp != placed.end() ? vp->second.rect : p.rect;
            sv.maxScroll = {sv.horizontal ? std::max(0.0f, r->rect.z - view.z) : 0.0f,
                            sv.vertical ? std::max(0.0f, r->rect.w - view.w) : 0.0f};
            r->rect.x -= std::clamp(sv.scroll.x, 0.0f, sv.maxScroll.x);
            r->rect.y -= std::clamp(sv.scroll.y, 0.0f, sv.maxScroll.y);
        }
        if (layout) {
            const std::vector<vec4> rects = layoutChildren(*layout, r->rect, sizes);
            for (usize i = 0; i < kids.size(); ++i) driven[kids[i].bits()] = rects[i];
        }
        r->screenRect = scaled(r->rect, p.scale);
        // Under a scroll view: clipped to it.
        const Clip clip = scene.has<UiScrollView>(parent) && canvasOf(scene, parent) != parent
                              ? p.clip.with(scaled(p.rect, p.scale), p.turn)
                              : p.clip;
        UiTurn turn = p.turn;
        if (const float angle = r->rotation + tweenAngle(scene, e, still); angle != 0.0f)
            turn = UiTurn::about({r->screenRect.x + r->screenRect.z * r->pivot.x, r->screenRect.y + r->screenRect.w * r->pivot.y}, angle).then(p.turn);
        r->turned = turn.v;
        placed[e.bits()] = {r->rect, p.scale, p.canvas, clip, turn};
        canvases[canvasIndex.at(p.canvas.bits())].second.push_back(e);
    }
    if (!out) return;

    // Canvases by order; equal orders keep the Hierarchy's.
    std::vector<usize> order(canvases.size());
    for (usize i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](usize a, usize b) { return canvases[a].first < canvases[b].first; });
    Drawer draw{*out, textures, fonts};
    bool keyboardShift = false; // the on-screen keyboard's (3.26)
    for (const EntityId e : uiObjects(scene))
        if (const UiKeyboard* k = scene.get<UiKeyboard>(e); k && k->open) keyboardShift = k->shift;
    draw.forceState = std::clamp(forceState, -1, 4);
    if (only == kNoEntity) draw.textScale = accessibility().textScale; // the UI Designer shows it as it's designed
    // The button an element belongs to (itself, or the nearest above it): its state's text color and scale.
    const auto buttonOf = [&](EntityId e) -> std::pair<EntityId, const UiButton*> {
        for (EntityId at = e; at != kNoEntity && scene.has<UiRect>(at); at = scene.parent(at))
            if (const UiButton* b = scene.get<UiButton>(at)) return {at, b};
        return {kNoEntity, nullptr};
    };
    const std::unordered_set<u64> off = offCheckmarks(scene);
    for (const usize i : order) {
        if (canvases[i].first == INT32_MIN) continue;
        const usize canvasFirstQuad = out->ui.size();
        for (const EntityId e : canvases[i].second) {
            if (!scene.isActiveInHierarchy(e) || hiddenBy(scene, off, e)) continue;
            const Placed& p = placed.at(e.bits());
            const vec4 px = scaled(p.rect, p.scale);
            draw.clip = p.clip;
            draw.turn = p.turn;
            const auto [buttonEntity, button] = buttonOf(e);
            const int state = !button ? 0 : draw.forceState >= 0 && button->enabled ? draw.forceState : buttonState(*button);
            const usize firstQuad = out->ui.size();
            if (const UiImage* img = scene.get<UiImage>(e); img && img->enabled) {
                const auto f = shows.fills.find(e.bits());
                if (f != shows.fills.end() && img->mode == UiImageMode::Filled) {
                    UiImage shown = *img; // a Filled image shows the value
                    shown.fill = f->second.t;
                    shown.fillDirection = f->second.direction;
                    draw.image(shown, px, p.scale, scene.get<UiButton>(e));
                } else {
                    draw.image(*img, px, p.scale, scene.get<UiButton>(e));
                }
                // Where the picture ends, which is smoothed when it's turned: not where its parts meet (Sliced, Tiled).
                if (!p.turn.none() && firstQuad < out->ui.size()) {
                    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                    for (usize qi = firstQuad; qi < out->ui.size(); ++qi) {
                        const vec4 q = out->ui[qi].rect;
                        x0 = std::min(x0, q.x), y0 = std::min(y0, q.y), x1 = std::max(x1, q.x + q.z), y1 = std::max(y1, q.y + q.w);
                    }
                    for (usize qi = firstQuad; qi < out->ui.size(); ++qi) {
                        const vec4 q = out->ui[qi].rect;
                        out->ui[qi].edges = static_cast<u8>((q.x < x0 + 0.01f ? 1 : 0) | (q.y < y0 + 0.01f ? 2 : 0) | (q.x + q.z > x1 - 0.01f ? 4 : 0) | (q.y + q.w > y1 - 0.01f ? 8 : 0));
                    }
                }
            }
            if (const UiText* t = scene.get<UiText>(e); t && t->enabled) {
                if (const auto ti = inputs.find(e.bits()); ti != inputs.end()) {
                    draw.textInput(*t, *scene.get<UiTextInput>(ti->second), px, p.scale);
                } else if (button) { // the button's state colors its texts (polish 3.16)
                    UiText tinted = *t;
                    tinted.color = t->color * buttonTextColor(*button, state);
                    // An on-screen keyboard's letter keys show capitals while Shift is on (3.26).
                    if (const UiKeyboardKey* key = scene.get<UiKeyboardKey>(buttonEntity);
                        key && key->action == UiKeyAction::Character && keyboardShift)
                        for (char& ch : tinted.text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                    draw.text(tinted, px, p.scale);
                } else {
                    draw.text(*t, px, p.scale);
                }
            }
            // From the element up, what each one does to all that's on it: a button's scale and a tween's (3.25), from the middle; its turn, around
            // its pivot (D-440); a tween's move, fade and tint.
            const float k = !button ? 1.0f : draw.forceState >= 0 ? buttonScale(*button, state) : button->scaleNow;
            if (firstQuad < out->ui.size())
                for (EntityId at = e; at != kNoEntity && at != p.canvas && scene.has<UiRect>(at) && placed.contains(at.bits()); at = scene.parent(at)) {
                    const UiTween* tw = scene.get<UiTween>(at);
                    UiTweenEffect fx = tw ? uiTweenEffect(*tw) : UiTweenEffect{};
                    if (still) { // it still fades
                        fx.offset = {};
                        fx.scale = {1.0f, 1.0f};
                        fx.angle = 0.0f;
                    }
                    const UiRect& rect = *scene.get<UiRect>(at);
                    if (at == buttonEntity) fx.scale = fx.scale * k;
                    const float angle = rect.rotation + fx.angle;
                    if (fx.identity() && angle == 0.0f) continue;
                    const Placed& tp = placed.at(at.bits());
                    const vec4 tr = scaled(tp.rect, tp.scale);
                    const vec2 c{tr.x + tr.z * 0.5f, tr.y + tr.w * 0.5f};
                    const vec2 pivot{tr.x + tr.z * rect.pivot.x, tr.y + tr.w * rect.pivot.y};
                    const UiTurn turn = angle != 0.0f ? UiTurn::about(pivot, angle) : UiTurn{};
                    const vec2 move = fx.offset * tp.scale;
                    const vec4 tint = toLinear(fx.tint);
                    for (usize qi = firstQuad; qi < out->ui.size(); ++qi) {
                        render::UiQuad& q = out->ui[qi];
                        // A quad that's turned already grows along its own sides (scaled unevenly it would lean, which it can't).
                        vec2 size = fx.scale;
                        if (q.rotation != 0.0f && size.x != size.y) {
                            const float cs = std::cos(q.rotation), sn = std::sin(q.rotation);
                            size = {std::hypot(cs * fx.scale.x, sn * fx.scale.y), std::hypot(sn * fx.scale.x, cs * fx.scale.y)};
                        }
                        const vec2 middle{q.rect.x + q.rect.z * 0.5f, q.rect.y + q.rect.w * 0.5f};
                        const vec2 to = turn.shown({c.x + (middle.x - c.x) * fx.scale.x, c.y + (middle.y - c.y) * fx.scale.y}) + move;
                        if (angle == 0.0f && q.rotation == 0.0f) {
                            q.rect = {c.x + (q.rect.x - c.x) * fx.scale.x + move.x, c.y + (q.rect.y - c.y) * fx.scale.y + move.y,
                                      q.rect.z * fx.scale.x, q.rect.w * fx.scale.y};
                        } else {
                            q.rect.z *= size.x;
                            q.rect.w *= size.y;
                            q.rect.x = to.x - q.rect.z * 0.5f;
                            q.rect.y = to.y - q.rect.w * 0.5f;
                            q.rotation -= angle * 3.14159265f / 180.0f;
                        }
                        q.color = {q.color.x * tint.x, q.color.y * tint.y, q.color.z * tint.z, q.color.w * tint.w * fx.alpha};
                    }
                }
        }
        // A world canvas (3.27): its quads become sprites at the canvas object's place, centred on it.
        const EntityId owner = canvasOwners[i];
        if (const UiCanvas* cv = scene.get<UiCanvas>(owner); cv && isWorldCanvas(*cv) && only == kNoEntity) {
            const math::vec3 origin = math::transformPoint(scene.worldMatrix(owner), {0.0f, 0.0f, 0.0f});
            const vec2 at{origin.x, origin.y};
            const float depth = origin.z;
            const DrawOrder drawn = drawOrder(out->sortingLayers, cv->sortingLayer, cv->order, origin.y);
            const float k = kWorldUiScale * std::max(0.01f, cv->pixelsPerUnit); // quad units per world unit
            const vec2 half{cv->resolution.x * kWorldUiScale * 0.5f, cv->resolution.y * kWorldUiScale * 0.5f};
            for (usize qi = canvasFirstQuad; qi < out->ui.size(); ++qi) {
                const render::UiQuad& q = out->ui[qi];
                render::SpriteDraw sd;
                sd.texture = q.texture;
                sd.center = {at.x + (q.rect.x + q.rect.z * 0.5f - half.x) / k, at.y - (q.rect.y + q.rect.w * 0.5f - half.y) / k};
                sd.size = {q.rect.z / k, q.rect.w / k};
                sd.rotation = -q.rotation; // y goes up there
                sd.depth = depth;
                sd.uvRect = q.uv;
                sd.color = q.color;
                sd.order = drawn.order;
                sd.sortY = drawn.sortY;
                sd.filter = q.filter;
                sd.emissive = cv->lit ? 0.0f : 1.0f;
                out->sprites.push_back(sd);
            }
            out->ui.resize(canvasFirstQuad);
        }
    }
}

} // namespace

void lookThroughPointer(const Scene& scene, UiInput& input, math::vec2 screen, float density) {
    if (!(screen.x > 0.0f) || !(screen.y > 0.0f)) return;
    const Scene::ScreenPart part = scene.screenPartAt({input.pointer.x / screen.x, input.pointer.y / screen.y});
    const math::vec4 px = part.pixels(screen);
    const bool whole = px.z >= screen.x && px.w >= screen.y;
    const CameraComponent* seen = scene.exists(part.camera) ? scene.get<CameraComponent>(part.camera) : nullptr;
    const bool main = whole || (part.camera == scene.mainCamera() && seen && seen->mode == CameraComponent::Mode::Orthographic2D);
    render::Camera2D camera;
    if (!(main ? scene.mainCamera2D(camera, px.w / density) : scene.camera2D(part.camera, camera, px.w / density))) return;
    const float scale = camera.screenPixelsPerUnit(density);
    // The camera is in the middle of its part: where in the world the middle of the screen would be, then.
    const math::vec2 middle{px.x + px.z * 0.5f - screen.x * 0.5f, px.y + px.w * 0.5f - screen.y * 0.5f}, at = camera.renderPosition(density);
    input.world = {true, {at.x - middle.x / scale, at.y + middle.y / scale}, scale, screen};
}

} // namespace ayana::scene
