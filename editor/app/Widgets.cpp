#include "Widgets.h"

#include "CommandPalette.h"
#include "ImGuiRenderer.h"

#include "Fonts.h"
#include "Icons.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <unordered_map>

namespace ayana::editor::ui {

ImVec2 textSize(ImFont* font, float size, std::string_view text) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

std::string shortened(ImFont* font, float size, std::string_view text, float width) {
    if (textSize(font, size, text).x <= width) return std::string(text);
    constexpr std::string_view kDots = "\xe2\x80\xa6";
    const float room = width - textSize(font, size, kDots).x;
    if (room <= 0.0f) return std::string(kDots);
    const char* end = nullptr;
    font->CalcTextSizeA(size, room, 0.0f, text.data(), text.data() + text.size(), &end); // where it stops fitting
    std::string out(text.data(), end);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + std::string(kDots);
}

void drawText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view text) {
    dl->AddText(font, size, pos, color, text.data(), text.data() + text.size());
}

namespace {
// A folder, solid (D-325). Lucide only has outlines, so it's drawn here, over the same 24 units and outline as its glyph.
void drawFolder(ImDrawList* dl, ImVec2 center, float size, ImU32 color, bool open) {
    const float s = size / 24.0f;
    const ImVec2 o{IM_ROUND(center.x - size * 0.5f), IM_ROUND(center.y - size * 0.5f)};
    struct Corner {
        float x, y, radius;
    };
    const auto fill = [&](std::initializer_list<Corner> shape) {
        const Corner* c = shape.begin();
        const size_t n = shape.size();
        for (size_t i = 0; i < n; ++i) {
            const Corner &before = c[(i + n - 1) % n], &at = c[i], &after = c[(i + 1) % n];
            const auto toward = [&](const Corner& to) { // where the rounding starts or ends
                const float dx = to.x - at.x, dy = to.y - at.y, t = at.radius / std::sqrt(dx * dx + dy * dy);
                return ImVec2{o.x + (at.x + dx * t) * s, o.y + (at.y + dy * t) * s};
            };
            dl->PathLineTo(toward(before));
            dl->PathBezierQuadraticCurveTo({o.x + at.x * s, o.y + at.y * s}, toward(after), 6);
        }
        dl->PathFillConcave(color);
    };
    if (!open) {
        fill({{1, 2, 3}, {9.2f, 2, 2}, {11.6f, 5, 1.5f}, {23, 5, 3}, {23, 21, 3}, {1, 21, 3}});
        return;
    }
    fill({{1, 2, 3}, {8.8f, 2, 2}, {11.2f, 5, 1.5f}, {20.5f, 5, 2.5f}, {20.5f, 9, 0.5f}, {5.8f, 9, 2}, {1, 18.5f, 0.5f}}); // the back
    fill({{7, 11, 1.8f}, {24, 11, 1.8f}, {20.2f, 21, 2.5f}, {2, 21, 1.5f}});                                               // the front, tipped
}
} // namespace

void drawIcon(ImDrawList* dl, const char* glyph, ImVec2 center, float size, ImU32 color) {
    const std::string_view name = glyph;
    if (name == icons::kFolder || name == icons::kFolderOpen) return drawFolder(dl, center, size, color, name == icons::kFolderOpen);
    ImFont* f = fonts().icons;
    const ImVec2 ts = textSize(f, size, glyph);
    dl->AddText(f, size, {IM_ROUND(center.x - ts.x * 0.5f), IM_ROUND(center.y - ts.y * 0.5f)}, color, glyph);
}

void icon(const char* glyph, ImU32 color, float size) {
    if (size <= 0.0f) size = metrics().iconSize;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy({size, size});
    drawIcon(ImGui::GetWindowDrawList(), glyph, {pos.x + size * 0.5f, pos.y + size * 0.5f}, size, color);
}

void text(std::string_view str, ImFont* font, float size, ImU32 color) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 ts = textSize(font, size, str);
    ImGui::Dummy(ts);
    drawText(ImGui::GetWindowDrawList(), font, size, pos, color, str);
}

ImU32 hoverColor(bool hovered, bool held, ImU32 normal, ImU32 hover) {
    return (hovered || held) ? hover : normal;
}

void helpTooltip(std::string_view text) {
    if (!ImGui::BeginTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 280.0f); // tooltips size to their content, so wrapping needs a width
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    debugRect("help.tip");
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

bool iconButton(const char* id, const char* glyph, float size, const char* tooltip, bool active, bool filled) {
    const ThemeColors& c = colors();
    if (size <= 0.0f) size = metrics().iconButton;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {size, size});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, c.accent.u32(), metrics().radiusInput);
    else if (filled) {
        dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, (hovered ? c.buttonHover : c.button).u32(), metrics().radiusButton);
        dl->AddRect(pos, {pos.x + size, pos.y + size}, c.buttonBorder.u32(), metrics().radiusButton);
    } else if (hovered) dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, c.bgHover.u32(), metrics().radiusInput);
    const ImU32 iconCol = active ? c.onAccent.u32() : (hovered ? c.textPrimary.u32() : c.iconDefault.u32());
    drawIcon(dl, glyph, {pos.x + size * 0.5f, pos.y + size * 0.5f}, metrics().iconSize, iconCol);
    if (tooltip && hovered && !anyPopupOpen()) ImGui::SetTooltip("%s", tooltip);
    return pressed;
}

namespace {
bool labeledButton(const char* id, const char* glyph, std::string_view label, ImVec2 size, ImU32 bg,
                   ImU32 bgHover, ImU32 border, ImU32 fg, bool disabled) {
    const ThemeMetrics& m = metrics();
    ImFont* font = fonts().semibold;
    const float fs = m.fontUi;
    const float iconW = glyph ? m.iconSize + 8.0f : 0.0f;
    const ImVec2 ts = textSize(font, fs, label);
    if (size.x <= 0.0f) size.x = ts.x + iconW + 28.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    if (disabled) ImGui::BeginDisabled();
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered() && !disabled;
    const bool held = ImGui::IsItemActive();
    if (disabled) ImGui::EndDisabled();
    const float alpha = disabled ? ImGui::GetStyle().DisabledAlpha : 1.0f;
    auto fade = [alpha](ImU32 col) {
        ImVec4 v = ImGui::ColorConvertU32ToFloat4(col);
        v.w *= alpha;
        return ImGui::ColorConvertFloat4ToU32(v);
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + size.x, pos.y + size.y};
    dl->AddRectFilled(pos, max, fade(hoverColor(hovered, held, bg, bgHover)), m.radiusButton);
    if (border) dl->AddRect(pos, max, fade(border), m.radiusButton);
    float x = pos.x + (size.x - ts.x - iconW) * 0.5f;
    const float cy = pos.y + size.y * 0.5f;
    if (glyph) {
        drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, fade(fg));
        x += iconW;
    }
    drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, fade(fg), label);
    return pressed && !disabled;
}

ImU32 lighten(ImU32 col, float amount) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(col);
    v.x += (1.0f - v.x) * amount;
    v.y += (1.0f - v.y) * amount;
    v.z += (1.0f - v.z) * amount;
    return ImGui::ColorConvertFloat4ToU32(v);
}
} // namespace

bool primaryButton(const char* id, const char* glyph, std::string_view label, ImVec2 size) {
    const ThemeColors& c = colors();
    return labeledButton(id, glyph, label, size, c.accent.u32(), lighten(c.accent.u32(), 0.08f), 0,
                         c.onAccent.u32(), false);
}

bool secondaryButton(const char* id, const char* glyph, std::string_view label, ImVec2 size, bool disabled) {
    const ThemeColors& c = colors();
    return labeledButton(id, glyph, label, size, c.button.u32(), c.buttonHover.u32(), c.buttonBorder.u32(),
                         c.textPrimary.u32(), disabled);
}

bool dashedButton(const char* id, const char* glyph, std::string_view label, float height) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const bool pressed = ImGui::InvisibleButton(id, {w, height});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + w, pos.y + height};
    dl->AddRectFilled(pos, max, (hovered ? c.buttonHover : c.button).u32(), m.radiusButton);
    // Dashed outline: short segments along a rounded-rect path.
    dl->PathRect({pos.x + 0.5f, pos.y + 0.5f}, {max.x - 0.5f, max.y - 0.5f}, m.radiusButton);
    ImVector<ImVec2> pts = dl->_Path;
    dl->PathClear();
    const ImU32 dash = c.borderDashed.u32();
    for (int i = 0; i < pts.Size; ++i) {
        const ImVec2 a = pts[i], b = pts[(i + 1) % pts.Size];
        const float len = ImSqrt(ImLengthSqr(ImVec2(b.x - a.x, b.y - a.y)));
        for (float t = 0.0f; t < len; t += 7.0f) {
            const float t1 = ImMin(t + 4.0f, len);
            dl->AddLine(ImLerp(a, b, t / len), ImLerp(a, b, t1 / len), dash, 1.0f);
        }
    }
    ImFont* font = fonts().semibold;
    const ImVec2 ts = textSize(font, m.fontUi, label);
    const float total = ts.x + (glyph ? m.iconSize + 6.0f : 0.0f);
    float x = pos.x + (w - total) * 0.5f;
    const float cy = pos.y + height * 0.5f;
    if (glyph) {
        drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize - 2.0f, c.textPrimary.u32());
        x += m.iconSize + 6.0f;
    }
    drawText(dl, font, m.fontUi, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), label);
    return pressed;
}

bool linkButton(const char* id, std::string_view label) {
    const ThemeColors& c = colors();
    ImFont* font = fonts().medium;
    const float fs = metrics().fontUi;
    const ImVec2 ts = textSize(font, fs, label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ts);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawText(dl, font, fs, pos, c.accentText.u32(), label);
    dl->AddLine({pos.x, pos.y + ts.y}, {pos.x + ts.x, pos.y + ts.y}, c.accentText.u32(), 1.0f);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return pressed;
}

bool segmented(const char* id, std::span<const char* const> labels, int& selected, float height, float segW,
               float fontSize) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float pad = 3.0f;
    const float w = segW * static_cast<float>(labels.size()) + pad * 2.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + w, pos.y + height}, c.bgPanel.u32(), m.radiusButton);
    dl->AddRect(pos, {pos.x + w, pos.y + height}, c.borderControl.u32(), m.radiusButton);
    bool changed = false;
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const ImVec2 sp{pos.x + pad + segW * static_cast<float>(i), pos.y + pad};
        const ImVec2 sz{segW, height - pad * 2.0f};
        ImGui::SetCursorScreenPos(sp);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("seg", sz) && selected != i) {
            selected = i;
            changed = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool on = selected == i;
        const ImVec2 smax{sp.x + sz.x, sp.y + sz.y};
        if (on) {
            dl->AddRectFilled(sp, smax, c.bgSelected.u32(), m.radiusInput);
            // 2px accent bottom inset line
            dl->AddRectFilled({sp.x + 4.0f, smax.y - 2.0f}, {smax.x - 4.0f, smax.y}, c.brand.u32(), 1.0f);
        } else if (hovered) {
            dl->AddRectFilled(sp, smax, c.bgHover.u32(), m.radiusInput);
        }
        ImFont* font = on ? fonts().semibold : fonts().regular;
        const float fs = fontSize > 0.0f ? fontSize : m.fontUi;
        const ImVec2 ts = textSize(font, fs, labels[static_cast<std::size_t>(i)]);
        drawText(dl, font, fs, {IM_ROUND(sp.x + (sz.x - ts.x) * 0.5f), IM_ROUND(sp.y + (sz.y - ts.y) * 0.5f)},
                 on ? c.textPrimary.u32() : c.textMuted.u32(), labels[static_cast<std::size_t>(i)]);
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({w, height});
    ImGui::PopID();
    return changed;
}

ImTextureID texture(rhi::TextureHandle handle) {
    return handle ? ImGuiRenderer::textureId(handle) : ImTextureID_Invalid;
}

namespace {
bool g_mixed = false, g_mixedChosen = false;
constexpr const char* kMixed = "\xe2\x80\x94"; // —
} // namespace

Mixed::Mixed(bool on) : m_before(g_mixed), m_beforeChosen(g_mixedChosen) {
    g_mixed = on;
    g_mixedChosen = false;
}
Mixed::~Mixed() {
    g_mixed = m_before;
    g_mixedChosen = m_beforeChosen;
}
bool Mixed::chosen() const { return g_mixedChosen; }
bool mixed() { return g_mixed; }

void mixedCover(float keepRight) {
    if (!g_mixed) return;
    if (ImGui::IsItemDeactivatedAfterEdit()) g_mixedChosen = true;
    if (ImGui::IsItemActive()) return;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 a = ImGui::GetItemRectMin(), b{ImGui::GetItemRectMax().x - keepRight, ImGui::GetItemRectMax().y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({a.x + 1.0f, a.y + 1.0f}, {b.x - 1.0f, b.y - 1.0f}, ImGui::GetColorU32(colors().bgInput.vec4()), style.FrameRounding);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {a.x + style.FramePadding.x, a.y + style.FramePadding.y}, ImGui::GetColorU32(ImGuiCol_Text), kMixed);
}

bool checkbox(const char* id, bool& value) {
    const ThemeColors& c = colors();
    const float size = metrics().checkboxSize;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {size, size});
    if (pressed) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + size, pos.y + size};
    dl->AddRectFilled(pos, max, c.checkFill.u32(), metrics().radiusSmall);
    dl->AddRect(pos, max, (ImGui::IsItemHovered() ? c.borderDashed : c.checkBorder).u32(), metrics().radiusSmall);
    if (g_mixed) { // neither: some are on
        dl->AddLine({pos.x + size * 0.28f, pos.y + size * 0.5f}, {pos.x + size * 0.72f, pos.y + size * 0.5f}, c.checkMark.u32(), 1.75f);
    } else if (value) {
        const float s = size;
        dl->AddPolyline(std::array{ImVec2{pos.x + s * 0.25f, pos.y + s * 0.52f}, ImVec2{pos.x + s * 0.43f, pos.y + s * 0.70f},
                                   ImVec2{pos.x + s * 0.76f, pos.y + s * 0.32f}}
                            .data(),
                        3, c.checkMark.u32(), 1.75f);
    }
    return pressed;
}

bool checkboxField(const char* id, bool& value) {
    const float h = metrics().inputHeight, size = metrics().checkboxSize;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImGui::SetCursorScreenPos({pos.x, IM_ROUND(pos.y + (h - size) * 0.5f)});
    const bool pressed = checkbox(id, value);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({size, h});
    ImGui::EndGroup();
    return pressed;
}

void rowBackground(ImDrawList* dl, ImVec2 min, ImVec2 max, bool selected, bool hovered) {
    const ThemeColors& c = colors();
    const float r = metrics().radiusSmall;
    if (selected) {
        dl->AddRectFilled(min, max, c.bgSelected.u32(), r);
        // "You are here", as the active tab's line (D-321).
        dl->AddRectFilled(min, {min.x + 3.0f, max.y}, c.brand.u32(), r, ImDrawFlags_RoundLeft);
    } else if (hovered) {
        dl->AddRectFilled(min, max, c.bgHover.u32(), r);
    }
}

void rowChevron(ImDrawList* dl, ImVec2 center, bool open) {
    drawIcon(dl, open ? icons::kChevronDown : icons::kChevronRight, center, 12.0f, colors().textSecondary.u32());
}

void diffLine(char sign, int number, std::string_view text) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImFont* font = fonts().mono;
    const float row = std::round(m.fontMono * 1.5f), wide = ImGui::GetContentRegionAvail().x, letter = textSize(font, m.fontMono, "0").x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::Dummy({wide, row});
    ImGui::PopStyleVar();
    if (!ImGui::IsItemVisible()) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Color tint = sign == '-' ? c.statusError : c.statusOk;
    if (sign != ' ') dl->AddRectFilled(p, {p.x + wide, p.y + row}, tint.withAlpha(0.14f).u32());
    const float y = std::round(p.y + (row - m.fontMono) * 0.5f - 1.0f);
    float x = p.x + 4.0f;
    if (number > 0) {
        const std::string n = std::to_string(number);
        drawText(dl, font, m.fontMono, {x + (4.0f - static_cast<float>(std::min<usize>(n.size(), 4))) * letter, y}, c.textFaint.u32(), n);
        x += 5.0f * letter;
    }
    if (sign != ' ') drawText(dl, font, m.fontMono, {x, y}, tint.u32(), std::string_view(&sign, 1));
    x += 2.0f * letter;
    std::string shown(text); // a tab as wide as in most scripts
    for (usize at = shown.find('\t'); at != std::string::npos; at = shown.find('\t', at)) shown.replace(at, 1, "    ");
    dl->PushClipRect({x, p.y}, {p.x + wide, p.y + row}, true);
    drawText(dl, font, m.fontMono, {x, y}, (sign == ' ' ? c.textMuted : c.textPrimary).u32(), shown);
    dl->PopClipRect();
}

int emptyState(const char* glyph, std::string_view title, std::string_view hint, std::initializer_list<EmptyAction> actions) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
    constexpr float kIcon = 22.0f, kGap = 8.0f, kButtonGap = 6.0f;
    const float wrap = std::clamp(room.x - 16.0f, 80.0f, 300.0f);
    const float titleSize = m.fontTitle, hintSize = m.fontUi;
    const ImVec2 ts = fonts().semibold->CalcTextSizeA(titleSize, FLT_MAX, wrap, title.data(), title.data() + title.size());
    // The buttons beside each other, or below each other in a narrow panel.
    float wide = 0.0f, widest = 0.0f;
    for (const EmptyAction& a : actions) {
        const float w = textSize(fonts().semibold, m.fontUi, a.label).x + (a.icon ? m.iconSize + 8.0f : 0.0f) + 28.0f;
        wide += w + (wide > 0.0f ? kButtonGap : 0.0f);
        widest = std::max(widest, w);
    }
    const bool stacked = wide > room.x;
    const int rows = actions.size() == 0 ? 0 : stacked ? static_cast<int>(actions.size()) : 1;
    // Each line of the hint is centered by itself.
    std::vector<std::string_view> lines;
    for (const char *at = hint.data(), *end = at + hint.size(); at < end;) {
        const char* to = fonts().regular->CalcWordWrapPosition(hintSize, at, end, wrap);
        if (to == at) ++to;
        lines.emplace_back(at, to);
        while (to < end && *to == ' ') ++to;
        at = to;
    }
    const float lineH = hintSize + 5.0f;
    const float total = kIcon + kGap + ts.y + (lines.empty() ? 0.0f : 4.0f + lineH * static_cast<float>(lines.size())) +
                        (rows ? 12.0f + static_cast<float>(rows) * (m.fieldHeight + kButtonGap) : 0.0f);
    const float cx = p.x + room.x * 0.5f;
    float y = p.y + std::max(8.0f, IM_ROUND((room.y - total) * 0.42f)); // a little above the middle
    drawIcon(dl, glyph, {cx, y + kIcon * 0.5f}, kIcon, c.textFaint.u32());
    y += kIcon + kGap;
    dl->AddText(fonts().semibold, titleSize, {IM_ROUND(cx - ts.x * 0.5f), y}, c.textSecondary.u32(), title.data(), title.data() + title.size(), wrap);
    y += ts.y + 4.0f;
    for (const std::string_view line : lines) {
        drawText(dl, fonts().regular, hintSize, {IM_ROUND(cx - textSize(fonts().regular, hintSize, line).x * 0.5f), y}, c.textMuted.u32(), line);
        y += lineH;
    }
    y += 12.0f;
    int pressed = -1, i = 0;
    float x = cx - wide * 0.5f;
    for (const EmptyAction& a : actions) {
        const float w = textSize(fonts().semibold, m.fontUi, a.label).x + (a.icon ? m.iconSize + 8.0f : 0.0f) + 28.0f;
        ImGui::SetCursorScreenPos({IM_ROUND(stacked ? cx - widest * 0.5f : x), y});
        if (secondaryButton(a.id, a.icon, a.label, {stacked ? widest : w, m.fieldHeight})) pressed = i;
        if (stacked) y += m.fieldHeight + kButtonGap;
        x += w + kButtonGap;
        ++i;
    }
    if (i == 0) {
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy({room.x, total});
    }
    return pressed;
}

PathFont::PathFont(float size) { ImGui::PushFont(fonts().path, size > 0.0f ? size : metrics().fontMono); }
PathFont::~PathFont() { ImGui::PopFont(); }

void keycap(std::string_view label) {
    const ThemeColors& c = colors();
    ImFont* font = fonts().mono;
    const float fs = metrics().fontMono;
    const ImVec2 ts = textSize(font, fs, label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size{ts.x + 14.0f, ts.y + 8.0f};
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, c.bgHover.u32(), metrics().radiusChip);
    drawText(dl, font, fs, {pos.x + 7.0f, pos.y + 4.0f}, c.textSecondary.u32(), label);
}

void badge(std::string_view label, ImU32 bg, ImU32 fg, ImFont* font) {
    if (!font) font = fonts().semibold;
    const float fs = metrics().fontCaption;
    const ImVec2 ts = textSize(font, fs, label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size{ts.x + 12.0f, ts.y + 6.0f};
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, bg, metrics().radiusChip);
    drawText(dl, font, fs, {pos.x + 6.0f, pos.y + 3.0f}, fg, label);
}

namespace {
std::vector<DebugRect>* g_debugRects = nullptr;
}
void collectDebugRects(std::vector<DebugRect>* out) { g_debugRects = out; }
void debugRect(std::string_view name, ImVec2 min, ImVec2 max) {
    if (g_debugRects) g_debugRects->push_back({std::string(name), min, max});
}
void debugRect(std::string_view name) {
    if (!g_debugRects) return;
    ImRect r(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); // the part that can be seen, and clicked
    r.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
    if (r.GetWidth() > 0.0f && r.GetHeight() > 0.0f) g_debugRects->push_back({std::string(name), r.Min, r.Max});
}

namespace {
std::vector<std::pair<ImVec2, ImVec2>>* g_dragRects = nullptr;
}
void collectDragFieldRects(std::vector<std::pair<ImVec2, ImVec2>>* out) { g_dragRects = out; }

bool dragFloat(const char* id, float* v, float speed, float lo, float hi, const char* format, ImGuiSliderFlags flags) {
    const ImGuiID gid = ImGui::GetID(id);
    const bool typing = ImGui::TempInputIsActive(gid); // double-click / Ctrl+click text entry
    if (!typing) ImGui::PushStyleColor(ImGuiCol_Text, 0);
    const bool changed = ImGui::DragFloat(id, v, speed, lo, hi, format, flags);
    if (g_mixed && ImGui::IsItemDeactivatedAfterEdit()) g_mixedChosen = true;
    if (g_dragRects) g_dragRects->emplace_back(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    // The cursor says what the field does: drag left / right, or (while editing) type (D-084).
    const bool editing = ImGui::TempInputIsActive(gid);
    if (editing) {
        // Clicking to type goes through ImGui's keyboard navigation: no focus ring for a click (STYLE.md section 7).
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ImGui::SetNavCursorVisible(false);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    } else if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (editing || ImGui::IsItemActive())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), colors().brand.u32(),
                                            ImGui::GetStyle().FrameRounding);
    else if (ImGui::IsItemHovered())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), colors().borderDashed.u32(),
                                            ImGui::GetStyle().FrameRounding);
    if (!typing) {
        ImGui::PopStyleColor();
        char buf[64];
        if (g_mixed) std::snprintf(buf, sizeof(buf), "%s", kMixed);
        else ImGui::DataTypeFormatString(buf, sizeof(buf), ImGuiDataType_Float, v, format);
        const ImVec2 r0 = ImGui::GetItemRectMin();
        const ImVec2 r1 = ImGui::GetItemRectMax();
        const float fs = ImGui::GetFontSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(r0, r1, true);
        dl->AddText(ImGui::GetFont(), fs, {r0.x + ImGui::GetStyle().FramePadding.x, IM_ROUND((r0.y + r1.y - fs) * 0.5f)},
                    ImGui::GetColorU32(ImGuiCol_Text), buf);
        dl->PopClipRect();
    }
    return changed;
}

bool slider(const char* id, float& v, float lo, float hi, float step, float width) {
    constexpr float kHandle = 12.0f;
    const ThemeColors& c = colors();
    // ImGui's own slider, unseen: its dragging, clicking and keyboard. The track and handle are drawn over it.
    for (const ImGuiCol col : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Border})
        ImGui::PushStyleColor(col, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, kHandle);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (metrics().inputHeight - ImGui::GetFontSize()) * 0.5f});
    ImGui::SetNextItemWidth(width);
    float at = std::clamp(v, lo, hi);
    bool changed = ImGui::SliderFloat(id, &at, lo, hi, "", ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_NoInput);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(6);
    if (changed) {
        if (step > 0.0f) at = std::clamp(lo + std::round((at - lo) / step) * step, lo, hi);
        changed = at != v;
        v = at;
    }
    debugRect(std::string("slider.") + id);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float t = std::clamp((v - lo) / (hi - lo), 0.0f, 1.0f), y = IM_ROUND((a.y + b.y) * 0.5f);
    const float x0 = a.x + 2.0f + kHandle * 0.5f, x1 = b.x - 2.0f - kHandle * 0.5f, x = x0 + (x1 - x0) * t; // as SliderBehavior places it
    const bool lit = ImGui::IsItemHovered() || ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({a.x + 2.0f, y - 1.5f}, {b.x - 2.0f, y + 1.5f}, ImGui::GetColorU32(c.sliderTrack.vec4()), 1.5f);
    dl->AddRectFilled({a.x + 2.0f, y - 1.5f}, {x, y + 1.5f}, ImGui::GetColorU32((lit ? c.brand : c.sliderFill).vec4()), 1.5f);
    if (!g_mixed || ImGui::IsItemActive()) dl->AddCircleFilled({x, y}, lit ? kHandle * 0.5f : kHandle * 0.5f - 1.0f, ImGui::GetColorU32((lit ? c.brand : c.sliderHandle).vec4()));
    return changed;
}

bool searchField(const char* id, char* buffer, int bufferSize, const char* hint, float width, float height,
                 const char* key) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + width, pos.y + height};
    // Fully rounded (a pill), like Unreal's search boxes (D-080).
    dl->AddRectFilled(pos, max, c.bgInput.u32(), (max.y - pos.y) * 0.5f);
    dl->AddRect(pos, max, c.borderControl.u32(), (max.y - pos.y) * 0.5f);
    drawIcon(dl, icons::kSearch, {pos.x + 15.0f, pos.y + height * 0.5f}, m.iconSize, c.textMuted.u32());
    float keyW = 0.0f;
    if (key) {
        ImFont* font = fonts().mono;
        const ImVec2 ts = textSize(font, m.fontMono, key);
        keyW = ts.x + 16.0f;
        const ImVec2 kp{max.x - keyW - 8.0f, pos.y + (height - ts.y - 8.0f) * 0.5f};
        dl->AddRectFilled(kp, {kp.x + keyW, kp.y + ts.y + 8.0f}, c.bgHover.u32(), m.radiusChip);
        drawText(dl, font, m.fontMono, {kp.x + 8.0f, kp.y + 4.0f}, c.textSecondary.u32(), key);
        keyW += 12.0f;
    }
    ImGui::SetCursorScreenPos({pos.x + 29.0f, pos.y + 1.0f});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, c.textMuted.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (height - 2.0f - ImGui::GetFontSize()) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::SetNextItemWidth(width - 29.0f - keyW - 8.0f);
    const bool changed = ImGui::InputTextWithHint(id, hint, buffer, static_cast<std::size_t>(bufferSize));
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height});
    return changed;
}

bool dropdownChip(const char* id, const char* glyph, std::string_view label, float height, ImU32 bg, ImU32 border,
                  float radius, float minWidth) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImFont* font = fonts().regular;
    const float fs = m.fontUi;
    const ImVec2 ts = textSize(font, fs, label);
    const float iconW = glyph ? m.iconSize + 8.0f : 0.0f;
    const float w = ImMax(minWidth, ts.x + iconW + 16.0f + 10.0f + 16.0f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {w, height});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + w, pos.y + height};
    dl->AddRectFilled(pos, max, hovered ? c.bgHover.u32() : bg, radius);
    if (border) dl->AddRect(pos, max, border, radius);
    float x = pos.x + 14.0f;
    const float cy = pos.y + height * 0.5f;
    if (glyph) {
        drawIcon(dl, glyph, {x + m.iconSize * 0.5f, cy}, m.iconSize, c.iconDefault.u32());
        x += iconW;
    }
    drawText(dl, font, fs, {x, IM_ROUND(cy - ts.y * 0.5f)}, c.textPrimary.u32(), label);
    drawIcon(dl, icons::kChevronDown, {max.x - 18.0f, cy}, m.iconSize - 2.0f, c.textSecondary.u32());
    return pressed;
}

void dialogShadow(ImDrawList* dl, ImVec2 min, ImVec2 max) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    // Four bands around the card, so the shadow never darkens the card itself.
    const float reach = 70.0f;
    const ImVec2 lo{min.x - reach, min.y - reach}, hi{max.x + reach, max.y + reach};
    const ImRect bands[4] = {{lo, {hi.x, min.y}}, {{lo.x, max.y}, hi}, {{lo.x, min.y}, {min.x, max.y}}, {{max.x, min.y}, {hi.x, max.y}}};
    constexpr int kSteps = 12;
    for (const ImRect& band : bands) {
        dl->PushClipRect(band.Min, band.Max, false);
        for (int i = kSteps; i >= 1; --i) {
            const float t = static_cast<float>(i) / kSteps;
            const float spread = 60.0f * t;
            dl->AddRectFilled({min.x - spread * 0.5f, min.y + 18.0f * t - spread * 0.4f},
                              {max.x + spread * 0.5f, max.y + 18.0f * t + spread * 0.5f},
                              c.shadow.withAlpha(0.09f / kSteps * static_cast<float>(kSteps - i + 1)).u32(),
                              m.radiusDialog + spread * 0.5f);
        }
        dl->PopClipRect();
    }
}

void beginFloatingWindow(const char* name, ImVec2 size, ImVec2 minSize) {
    const ThemeColors& c = colors();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiWindow* was = ImGui::FindWindowByName(name);
    const bool own = was && was->WasActive ? was->ViewportOwned : ImGui::GetPlatformIO().Viewports.Size > 1;
    if (own) { // as in beginDialog
        ImGuiWindowClass ownClass;
        ownClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass(&ownClass);
    }
    const ImVec2 room{vp->Size.x - 32.0f, vp->Size.y - 32.0f}; // the Hub's window can be smaller than it
    ImGui::SetNextWindowSizeConstraints({ImMin(minSize.x, room.x), ImMin(minSize.y, room.y)}, own ? ImVec2{FLT_MAX, FLT_MAX} : room);
    ImGui::SetNextWindowSize({ImMin(size.x, room.x), ImMin(size.y, room.y)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowPos({vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f}, ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, own ? 0.0f : metrics().radiusDialog); // a system window is square
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgPanel.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    const ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();
    dialogShadow(dl, w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y});
    dl->PopClipRect();
}

bool floatingTitle(std::string_view title) {
    const ThemeColors& c = colors();
    const ImGuiWindow* w = ImGui::GetCurrentWindow();
    constexpr float kHeader = 40.0f, kClose = 24.0f;
    const float fs = metrics().fontUi + 2.0f, cy = w->Pos.y + kHeader * 0.5f;
    drawText(ImGui::GetWindowDrawList(), fonts().semibold, fs, {w->Pos.x + 14.0f, IM_ROUND(cy - textSize(fonts().semibold, fs, title).y * 0.5f)},
             c.textPrimary.u32(), title);
    ImGui::GetWindowDrawList()->AddLine({w->Pos.x + 1.0f, w->Pos.y + kHeader}, {w->Pos.x + w->Size.x - 1.0f, w->Pos.y + kHeader}, c.borderPanel.u32());
    ImGui::SetCursorScreenPos({w->Pos.x + w->Size.x - 10.0f - kClose, cy - kClose * 0.5f});
    const bool clicked = iconButton("##close", icons::kX, kClose, "Close (Esc)");
    return clicked || (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
                       !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId));
}

bool beginDialog(const char* name, bool* open, ImGuiWindowFlags flags, bool closeButton) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    // With panels in windows of their own, so is a dialog: in the main window it could open behind one (D-241). It stays
    // the kind of window that it opened as.
    const ImGuiWindow* was = ImGui::FindWindowByName(name);
    const bool own = was && was->WasActive ? was->ViewportOwned : ImGui::GetPlatformIO().Viewports.Size > 1;
    if (own) {
        ImGuiWindowClass ownClass;
        ownClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass(&ownClass);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, own ? 0.0f : m.radiusDialog); // a system window is square
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.bgPanel.u32());
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgPanel.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, c.borderControl.u32());
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, c.shadow.u32());
    const bool visible = ImGui::BeginPopupModal(name, open, flags | ImGuiWindowFlags_NoTitleBar);
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);
    if (!visible) return false;
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();
    dialogShadow(dl, w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y});
    dl->PopClipRect();
    // Title row: the name (up to "##"), a close button on the right.
    std::string_view title = name;
    if (const auto hash = title.find("##"); hash != std::string_view::npos) title = title.substr(0, hash);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float rowH = 26.0f;
    const ImVec2 ts = textSize(fonts().semibold, m.fontUi + 2.5f, title);
    drawText(dl, fonts().semibold, m.fontUi + 2.5f, {p.x, IM_ROUND(p.y + (rowH - ts.y) * 0.5f)}, c.textPrimary.u32(), title);
    if (closeButton) {
        const float bs = 24.0f;
        ImGui::SetCursorScreenPos({w->Pos.x + w->Size.x - w->WindowPadding.x - bs + 4.0f, p.y + (rowH - bs) * 0.5f});
        if (iconButton("##dialogClose", icons::kX, bs, "Close (Esc)")) {
            if (open) *open = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SetCursorScreenPos({p.x, p.y + rowH + 10.0f});
    return true;
}

// --- Menus ------------------------------------------------------------------------------------
// One look for every menu, submenu, context menu and dropdown list (D-314).

namespace {

constexpr int kMenuStyleVars = 5, kMenuStyleColors = 2;
constexpr float kMenuMinWidth = 180.0f;
constexpr float kMenuPadX = 5.0f, kMenuPadY = 5.0f; // around the rows' highlights
constexpr float kMenuTextInset = 11.0f;             // a label or shortcut from its highlight's edges
constexpr float kMenuGutter = 28.0f;                // where labels start when a row has an icon or a check
constexpr float kMenuRoom = 230.0f;                 // about what a menu takes, to pick the side it opens to
constexpr float kMenuRoomBelow = 320.0f;            // with less below its button, it may open above
constexpr float kMenuSubGap = 6.0f;                 // a menu below its button
constexpr const char* kReserve = "        ";        // width for the gutter and the label's inset, in ImGui's columns

float menuHalfGap() { return (metrics().menuRow - metrics().fontMenu) * 0.5f; } // a row above and below its text

// An open menu: when it opened and the corner it grows from (Reduce motion: at once), and where it was asked to open.
struct MenuMotion {
    double opened = 0.0;
    float right = 0.0f, bottom = 0.0f; // 1: from that side
};
struct MenuAnchor {
    ImVec2 min, max;
};
bool g_menuMotion = false;
std::unordered_map<ImGuiID, MenuMotion> g_openMenus;
std::unordered_map<ImGuiID, MenuAnchor> g_menuAnchors;

// A menu opened in the main window stays in it: moving up or left, or scrolling, when there's little room. ImGui would
// give it a window of the system's instead, a square one with nothing behind it to blur (D-320).
void keepMenuInside() {
    const ImGuiViewport* main = ImGui::GetMainViewport();
    if (ImGui::GetWindowViewport() == main) ImGui::SetNextWindowViewport(main->ID);
}
// In a panel's own small window a menu can still need one: square, as that window is.
bool ownWindow() { return ImGui::GetCurrentWindow()->ViewportOwned; }

// Before a menu window begins. Whole points, or a scrollbar shows.
void pushMenuWindowStyle() {
    keepMenuInside();
    const HubColors& h = hubColors();
    ImGui::PushStyleColor(ImGuiCol_PopupBg, h.menu.u32());
    ImGui::PushStyleColor(ImGuiCol_Border, h.menuBorder.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {kMenuPadX, std::ceil(kMenuPadY + menuHalfGap())});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {14.0f, metrics().menuRow - metrics().fontMenu});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, metrics().radiusMenu);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0.0f); // a long menu has arrows at its ends instead (menuArrows)
}

void popMenuWindowStyle() {
    ImGui::PopStyleVar(kMenuStyleVars);
    ImGui::PopStyleColor(kMenuStyleColors);
}

// A soft shadow around the current (menu) window, outside its card.
void menuShadow() {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImDrawList* dl = w->DrawList;
    const ImVec2 min = w->Pos, max{w->Pos.x + w->Size.x, w->Pos.y + w->Size.y};
    const float reach = 28.0f;
    const ImVec2 lo{min.x - reach, min.y - reach}, hi{max.x + reach, max.y + reach};
    const ImRect bands[4] = {{lo, {hi.x, min.y}}, {{lo.x, max.y}, hi}, {{lo.x, min.y}, {min.x, max.y}}, {{max.x, min.y}, {hi.x, max.y}}};
    constexpr int kSteps = 8;
    for (const ImRect& band : bands) {
        dl->PushClipRect(band.Min, band.Max, false);
        for (int i = kSteps; i >= 1; --i) {
            const float t = static_cast<float>(i) / kSteps;
            const float spread = 22.0f * t;
            dl->AddRectFilled({min.x - spread * 0.5f, min.y + 8.0f * t - spread * 0.3f},
                              {max.x + spread * 0.5f, max.y + 8.0f * t + spread * 0.5f},
                              colors().shadow.withAlpha(0.11f / kSteps * static_cast<float>(kSteps - i + 1)).u32(),
                              metrics().radiusMenu + spread * 0.5f);
        }
        dl->PopClipRect();
    }
}

// A menu's background in a part of its window: what's behind it, blurred, under the menu's color (D-315).
void menuGlass(ImDrawList* dl, ImVec2 min, ImVec2 max, ImDrawFlags corners) {
    const HubColors& h = hubColors();
    const float r = ownWindow() ? 0.0f : metrics().radiusMenu;
    const ImGuiViewport* v = ImGui::GetWindowViewport();
    const auto uv = [v](ImVec2 p) { return ImVec2{(p.x - v->Pos.x) / v->Size.x, (p.y - v->Pos.y) / v->Size.y}; };
    dl->AddRectFilled(min, max, h.menu.u32(), r, corners);
    dl->AddImageRounded(ImGuiRenderer::kFrosted, min, max, uv(min), uv(max), IM_COL32_WHITE, r, corners);
    dl->AddRectFilled(min, max, h.menuGlass.u32(), r, corners);
}

void menuBackground() {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const ImVec2 max{w->Pos.x + w->Size.x, w->Pos.y + w->Size.y};
    w->DrawList->PushClipRect(w->Pos, max, false);
    menuGlass(w->DrawList, w->Pos, max, ImDrawFlags_RoundAll);
    w->DrawList->AddRect(w->Pos, max, hubColors().menuBorder.u32(), ownWindow() ? 0.0f : metrics().radiusMenu);
    w->DrawList->PopClipRect();
}

// A menu longer than its window has an arrow at the end with more rows; the mouse over it scrolls there.
constexpr float kMenuArrow = 22.0f;
bool menuArrow(const ImGuiWindow* w, bool down) { return down ? w->Scroll.y < w->ScrollMax.y - 0.5f : w->Scroll.y > 0.5f; }
ImRect menuArrowRect(const ImGuiWindow* w, bool down) {
    const float bottom = w->Pos.y + w->Size.y;
    return {{w->Pos.x, down ? bottom - kMenuArrow : w->Pos.y}, {w->Pos.x + w->Size.x, down ? bottom : w->Pos.y + kMenuArrow}};
}
bool overMenuArrow(const ImGuiWindow* w) {
    for (const bool down : {false, true})
        if (menuArrow(w, down) && menuArrowRect(w, down).Contains(ImGui::GetIO().MousePos)) return true;
    return false;
}
void menuArrows() {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    for (const bool down : {false, true}) {
        if (!menuArrow(w, down)) continue;
        const ImRect r = menuArrowRect(w, down);
        w->DrawList->PushClipRect(r.Min, r.Max, false);
        menuGlass(w->DrawList, {r.Min.x + 1.0f, r.Min.y + (down ? 0.0f : 1.0f)}, {r.Max.x - 1.0f, r.Max.y - (down ? 1.0f : 0.0f)},
                  down ? ImDrawFlags_RoundBottom : ImDrawFlags_RoundTop);
        drawIcon(w->DrawList, down ? icons::kChevronDown : icons::kChevronUp, r.GetCenter(), 13.0f, hubColors().textPrimary.u32());
        w->DrawList->PopClipRect();
        if (r.Contains(ImGui::GetIO().MousePos) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            ImGui::SetScrollY(w, std::clamp(w->Scroll.y + (down ? 600.0f : -600.0f) * ImGui::GetIO().DeltaTime, 0.0f, w->ScrollMax.y));
    }
}

// Whether the current menu has a row with an icon or a check: then every label leaves room for it. Known after the
// menu's first frame, which ImGui doesn't show (it measures the menu).
bool* menuGutter(ImGuiWindow* w) { return w->StateStorage.GetBoolRef(ImHashStr("##menuGutter", 0, w->ID), false); }

// Inside a menu window that just began: its font and shadow.
void openedMenuWindow(MenuMotion from = {}) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->Appearing) {
        *menuGutter(w) = false;
        from.opened = ImGui::GetTime();
        g_openMenus[w->ID] = from;
    }
    ImGui::PushFont(fonts().regular, metrics().fontMenu);
    menuShadow();
    menuBackground();
}

// It fades in and grows from the corner under its button (D-304).
void closingMenuWindow() {
    menuArrows();
    ImGui::PopFont();
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const auto it = g_openMenus.find(w->ID);
    if (!g_menuMotion || it == g_openMenus.end()) return;
    const float left = 1.0f - std::clamp(static_cast<float>(ImGui::GetTime() - it->second.opened) / kHubMotion.menu, 0.0f, 1.0f);
    const float shown = 1.0f - left * left * left;
    if (shown > 0.999f) return;
    const float s = kHubMotion.menuScale + (1.0f - kHubMotion.menuScale) * shown;
    const ImVec2 pivot{w->Pos.x + w->Size.x * it->second.right, w->Pos.y + w->Size.y * it->second.bottom};
    for (ImDrawVert& v : w->DrawList->VtxBuffer) {
        v.pos.x = pivot.x + (v.pos.x - pivot.x) * s;
        v.pos.y = pivot.y + (v.pos.y - pivot.y) * s;
        const auto alpha = static_cast<ImU32>(static_cast<float>(v.col >> IM_COL32_A_SHIFT & 0xFF) * shown);
        v.col = (v.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
    }
}

// ImGui draws the row (hit-testing, navigation, the reserved column widths) with invisible colors; the visible
// row is drawn by drawMenuRow on top.
void pushInvisibleRow() {
    const ImVec4 clear{0, 0, 0, 0};
    ImGui::PushStyleColor(ImGuiCol_Text, clear);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, clear);
    ImGui::PushStyleColor(ImGuiCol_Header, clear);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, clear);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, clear);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, clear);
}
constexpr int kInvisibleRowColors = 6;

std::string_view visibleLabel(const char* label) {
    const std::string_view s(label);
    const size_t hash = s.find("##");
    return hash == std::string_view::npos ? s : s.substr(0, hash);
}

struct RowPlace {
    ImGuiWindow* window = nullptr;
    ImVec2 textPos; // ImGui's text position for the row (the line's top-left)
};

RowPlace placeRow() {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    return {w, w->DC.CursorPos};
}

ImRect rowRect(const RowPlace& r) {
    const float top = r.textPos.y - menuHalfGap();
    return {{r.window->WorkRect.Min.x, top}, {r.window->WorkRect.Max.x, top + metrics().menuRow}};
}

struct MenuRow {
    const char* icon = nullptr;
    std::string_view label;
    const char* shortcut = nullptr;
    bool checked = false, enabled = true, highlighted = false, submenu = false;
};

void drawMenuRow(const RowPlace& place, const MenuRow& row) {
    const HubColors& h = hubColors();
    const float fs = metrics().fontMenu;
    ImDrawList* dl = place.window->DrawList;
    const ImRect r = rowRect(place);
    const float cy = (r.Min.y + r.Max.y) * 0.5f;
    const bool lit = row.highlighted && row.enabled;
    if (lit) dl->AddRectFilled(r.Min, r.Max, colors().brand.u32(), metrics().radiusMenuRow);
    const ImU32 text = (lit ? colors().onAccent : row.enabled ? h.textPrimary : h.textFaint).u32();
    const ImU32 dim = (lit ? colors().onAccent : row.enabled ? h.textSecondary : h.textFaint).u32();
    bool* gutter = menuGutter(place.window);
    *gutter |= row.checked || row.icon;
    if (row.checked) drawIcon(dl, icons::kCheck, {r.Min.x + 14.0f, cy}, 12.0f, text);
    else if (row.icon) drawIcon(dl, row.icon, {r.Min.x + 14.0f, cy}, 13.0f, text);
    ImFont* font = fonts().regular;
    const ImVec2 ls = textSize(font, fs, row.label);
    drawText(dl, font, fs, {IM_ROUND(r.Min.x + (*gutter ? kMenuGutter : kMenuTextInset)), IM_ROUND(cy - ls.y * 0.5f)}, text, row.label);
    if (row.submenu) {
        drawIcon(dl, icons::kChevronRight, {r.Max.x - 13.0f, cy}, 13.0f, text);
    } else if (row.shortcut && *row.shortcut) {
        const ImVec2 ss = textSize(font, fs, row.shortcut);
        drawText(dl, font, fs, {IM_ROUND(r.Max.x - kMenuTextInset - ss.x), IM_ROUND(cy - ss.y * 0.5f)}, dim, row.shortcut);
    }
}

// The row's highlight: hovered with the mouse, or the keyboard-navigation cursor on it.
bool rowHighlighted() {
    ImGuiContext& g = *GImGui;
    return ImGui::IsItemHovered() || (g.NavCursorVisible && g.NavId == g.LastItemData.ID && g.NavWindow == g.CurrentWindow);
}

} // namespace

bool anyPopupOpen() { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }

static std::map<std::string, std::string, std::less<>> g_changedShortcuts;
void setChangedShortcuts(std::map<std::string, std::string, std::less<>> usualToNow) { g_changedShortcuts = std::move(usualToNow); }

std::string menuShortcut(std::string_view keys) {
    if (keys.starts_with('=')) keys.remove_prefix(1); // exactly these
    else if (const auto now = g_changedShortcuts.find(keys); now != g_changedShortcuts.end()) keys = now->second;
    if (keys.empty()) return {};
#if defined(__APPLE__)
    std::string shown = displayShortcut(std::string(keys), true);
    for (const auto& [key, sign] : {std::pair{"Del", "⌫"}, {"Space", "Space"}})
        if (shown.ends_with(key)) shown.replace(shown.size() - std::strlen(key), std::string::npos, sign);
    return shown;
#else
    std::string shown(keys);
    if (const auto at = shown.find("Mod"); at != std::string::npos) shown.replace(at, 3, "Ctrl");
    return shown;
#endif
}

const char* revealLabel() {
#if defined(__APPLE__)
    return "Show in Finder";
#elif defined(_WIN32)
    return "Show in Explorer";
#else
    return "Show in File Manager";
#endif
}

void setMenuMotion(bool on) { g_menuMotion = on; }

void openMenu(const char* id) { openMenu(id, ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }

void openMenu(const char* id, ImVec2 min, ImVec2 max) {
    g_menuAnchors[ImGui::GetID(id)] = {min, max};
    ImGui::OpenPopup(id);
}

bool beginPopup(const char* id, float minWidth) {
    const ImGuiID gid = ImGui::GetID(id);
    if (!ImGui::IsPopupOpen(gid, ImGuiPopupFlags_None)) {
        g_menuAnchors.erase(gid);
        GImGui->NextWindowData.ClearFlags(); // as BeginPopup does when it's closed
        return false;
    }
    // Below its button and lined up with it; above, or by its right edge, where there's more room.
    MenuMotion from;
    float tallest = ImGui::GetMainViewport()->Size.y * 0.8f; // then it scrolls
    if (const auto it = g_menuAnchors.find(gid); it != g_menuAnchors.end()) {
        const MenuAnchor& a = it->second;
        const ImRect room = ImGui::GetPopupAllowedExtentRect(ImGui::GetCurrentWindow());
        from.right = a.min.x + std::max(minWidth, kMenuRoom) > room.Max.x ? 1.0f : 0.0f;
        const float above = a.min.y - room.Min.y, below = room.Max.y - a.max.y;
        from.bottom = below < kMenuRoomBelow && above > below ? 1.0f : 0.0f;
        tallest = std::min(tallest, std::max(100.0f, (from.bottom > 0.0f ? above : below) - kMenuSubGap - 8.0f));
        ImGui::SetNextWindowPos({from.right > 0.0f ? a.max.x : a.min.x, from.bottom > 0.0f ? a.min.y - kMenuSubGap : a.max.y + kMenuSubGap},
                                ImGuiCond_Appearing, {from.right, from.bottom});
    } else if (GImGui->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasPos) {
        from.right = GImGui->NextWindowData.PosPivotVal.x;
    }
    pushMenuWindowStyle();
    ImGui::SetNextWindowSizeConstraints({std::max(minWidth, kMenuMinWidth), 0.0f}, {FLT_MAX, tallest});
    if (!ImGui::BeginPopup(id)) {
        popMenuWindowStyle();
        return false;
    }
    openedMenuWindow(from);
    return true;
}

bool beginPopupContextItem(const char* id, ImGuiPopupFlags flags) {
    pushMenuWindowStyle();
    ImGui::SetNextWindowSizeConstraints({kMenuMinWidth, 0.0f}, {FLT_MAX, ImGui::GetMainViewport()->Size.y - 16.0f});
    if (!ImGui::BeginPopupContextItem(id, flags)) {
        popMenuWindowStyle();
        return false;
    }
    openedMenuWindow();
    return true;
}

bool beginPopupContextWindow(const char* id, ImGuiPopupFlags flags) {
    pushMenuWindowStyle();
    ImGui::SetNextWindowSizeConstraints({kMenuMinWidth, 0.0f}, {FLT_MAX, ImGui::GetMainViewport()->Size.y - 16.0f});
    if (!ImGui::BeginPopupContextWindow(id, flags)) {
        popMenuWindowStyle();
        return false;
    }
    openedMenuWindow();
    return true;
}

void endPopup() {
    closingMenuWindow();
    ImGui::EndPopup();
    popMenuWindowStyle();
}

bool beginMenu(const char* label, bool enabled, const char* icon) {
    const RowPlace place = placeRow();
    keepMenuInside();
    // A long list (a project's scenes) scrolls instead of leaving the screen.
    ImGui::SetNextWindowSizeConstraints({kMenuMinWidth, 0.0f}, {FLT_MAX, ImGui::GetMainViewport()->Size.y * 0.7f});
    pushInvisibleRow();
    const bool open = ImGui::BeginMenuEx(label, kReserve, enabled);
    ImGui::PopStyleColor(kInvisibleRowColors);
    // When open, the current window is now the submenu: draw the row into the parent menu's list.
    const ImRect r = rowRect(place);
    const bool hovered = enabled && ImGui::IsMouseHoveringRect(r.Min, r.Max, false);
    drawMenuRow(place, {.icon = icon, .label = visibleLabel(label), .enabled = enabled, .highlighted = open || hovered, .submenu = true});
    if (g_debugRects) debugRect(std::string("menu.") + label, r.Min, r.Max);
    if (open) openedMenuWindow();
    return open;
}

void endMenu() {
    menuArrows();
    ImGui::PopFont(); // no motion: moving between submenus should be instant
    ImGui::EndMenu();
}

bool beginMenuBarMenu(const char* label, bool enabled) {
    pushMenuWindowStyle();
    ImGui::SetNextWindowSizeConstraints({kMenuMinWidth + 40.0f, 0.0f}, {FLT_MAX, FLT_MAX});
    // The bar's own label keeps ImGui's look (the top bar styles it); only the popup is a menu card.
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, colors().bgHover.u32());
    ImGui::PushStyleColor(ImGuiCol_Header, colors().bgHover.u32());
    const bool open = ImGui::BeginMenu(label, enabled);
    ImGui::PopStyleColor(2);
    if (!open) {
        popMenuWindowStyle();
        return false;
    }
    openedMenuWindow();
    return true;
}

void endMenuBarMenu() {
    menuArrows();
    ImGui::PopFont();
    ImGui::EndMenu();
    popMenuWindowStyle();
}

bool iconMenuItem(const char* icon, const char* label, const char* shortcut, bool checked, bool enabled) {
    const RowPlace place = placeRow();
    const std::string keys = shortcut ? menuShortcut(shortcut) : std::string();
    shortcut = shortcut ? keys.c_str() : nullptr;
    pushInvisibleRow();
    // Under an arrow, a row can't be clicked.
    const bool pressed = ImGui::MenuItemEx(label, kReserve, shortcut, checked, enabled && !overMenuArrow(place.window));
    ImGui::PopStyleColor(kInvisibleRowColors);
    drawMenuRow(place, {.icon = icon, .label = visibleLabel(label), .shortcut = shortcut, .checked = checked, .enabled = enabled,
                        .highlighted = rowHighlighted()});
    if (g_debugRects) debugRect(std::string("menu.") + label);
    return pressed;
}

bool menuItem(const char* label, const char* shortcut, bool checked, bool enabled) {
    return iconMenuItem(nullptr, label, shortcut, checked, enabled);
}

bool menuItem(const char* label, const char* shortcut, bool* checked, bool enabled) {
    const bool on = checked && *checked;
    if (!menuItem(label, shortcut, on, enabled)) return false;
    if (checked) *checked = !*checked;
    return true;
}

void menuSeparator() {
    // A 1 px line in an 11 px band between two rows, as wide as the labels.
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const float y = IM_ROUND(w->DC.CursorPos.y - menuHalfGap() + 5.0f) + 0.5f;
    w->DrawList->AddLine({w->WorkRect.Min.x + kMenuTextInset, y}, {w->WorkRect.Max.x - kMenuTextInset, y}, hubColors().menuLine.u32());
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::Dummy({0.0f, 11.0f});
    ImGui::PopStyleVar();
}

void menuHeading(std::string_view text) {
    // A small label above a group of rows.
    const ThemeMetrics& m = metrics();
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const ImVec2 p = w->DC.CursorPos;
    const ImVec2 ts = textSize(fonts().semibold, m.fontCaption, text);
    drawText(w->DrawList, fonts().semibold, m.fontCaption, {IM_ROUND(w->WorkRect.Min.x + kMenuTextInset), IM_ROUND(p.y + (m.fontMenu - ts.y) * 0.5f)},
             hubColors().textSecondary.u32(), text);
    ImGui::Dummy({ts.x + kMenuTextInset * 2.0f, m.fontMenu});
}

// --- Dropdown lists ---------------------------------------------------------------------------

bool beginCombo(const char* id, const char* preview, ImGuiComboFlags flags) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->SkipItems) return false;
    const ThemeColors& c = colors();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImGuiID gid = ImGui::GetID(id);
    const ImVec2 p = w->DC.CursorPos;
    const ImRect bb(p, {p.x + ImGui::CalcItemWidth(), p.y + ImGui::GetFrameHeight()});
    GImGui->NextWindowData.ClearFlags();
    ImGui::ItemSize(bb, style.FramePadding.y);
    if (!ImGui::ItemAdd(bb, gid, &bb)) return false;
    if (g_mixed && preview) preview = kMixed;
    if (g_debugRects && preview) debugRect(std::string("combo.") + preview, bb.Min, bb.Max);
    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, gid, &hovered, &held);
    const ImGuiID popup = ImHashStr("##ComboPopup", 0, gid); // as ImGui's own
    bool open = ImGui::IsPopupOpen(popup, ImGuiPopupFlags_None);
    if (pressed && !open) {
        ImGui::OpenPopupEx(popup, ImGuiPopupFlags_None);
        open = true;
    }
    // The field: like the others, with a chevron.
    ImDrawList* dl = w->DrawList;
    dl->AddRectFilled(bb.Min, bb.Max, ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
    dl->AddRect(bb.Min, bb.Max, ImGui::GetColorU32((open || hovered ? c.borderDashed : c.borderControl).u32()), style.FrameRounding);
    ImGui::RenderNavCursor(bb, gid);
    const float cy = (bb.Min.y + bb.Max.y) * 0.5f, chevron = 20.0f;
    if (preview) {
        const char* end = ImGui::FindRenderedTextEnd(preview);
        dl->PushClipRect(bb.Min, {bb.Max.x - chevron, bb.Max.y}, true);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {bb.Min.x + style.FramePadding.x, IM_ROUND(cy - ImGui::GetFontSize() * 0.5f)},
                    ImGui::GetColorU32(ImGuiCol_Text), preview, end);
        dl->PopClipRect();
    }
    drawIcon(dl, icons::kChevronDown, {bb.Max.x - 12.0f, cy}, 12.0f, ImGui::GetColorU32((hovered || open ? c.textPrimary : c.textSecondary).u32()));
    if (!open) return false;
    ImGui::PushFont(fonts().regular, metrics().fontMenu); // the list's height counts rows of this font
    pushMenuWindowStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {kMenuPadX, style.FramePadding.y}); // the list's side padding
    const bool shown = ImGui::BeginComboPopup(popup, bb, flags);
    ImGui::PopStyleVar();
    if (!shown) {
        popMenuWindowStyle();
        ImGui::PopFont();
        return false;
    }
    openedMenuWindow();
    return true;
}

void endCombo() {
    closingMenuWindow();
    ImGui::EndCombo();
    popMenuWindowStyle();
    ImGui::PopFont();
}

bool comboItem(const char* label, bool selected) {
    const bool pressed = iconMenuItem(nullptr, label, nullptr, selected && !g_mixed);
    debugRect(std::string("combo.") + label);
    if (pressed && selected) g_mixedChosen = true;
    if (selected && ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus(); // and scrolls to it
    return pressed;
}

} // namespace ayana::editor::ui
