#include "Widgets.h"

#include "ImGuiRenderer.h"

#include "Fonts.h"
#include "Icons.h"

#include <imgui_internal.h>

#include <array>
#include <string>

namespace ayana::editor::ui {

ImVec2 textSize(ImFont* font, float size, std::string_view text) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

void drawText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, std::string_view text) {
    dl->AddText(font, size, pos, color, text.data(), text.data() + text.size());
}

void drawIcon(ImDrawList* dl, const char* glyph, ImVec2 center, float size, ImU32 color) {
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

bool iconButton(const char* id, const char* glyph, float size, const char* tooltip, bool active) {
    const ThemeColors& c = colors();
    if (size <= 0.0f) size = metrics().iconButton;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {size, size});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, c.accent.u32(), metrics().radiusInput);
    else if (hovered) dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, c.bgHover.u32(), metrics().radiusInput);
    const ImU32 iconCol = active ? c.onAccent.u32() : (hovered ? c.textPrimary.u32() : c.iconDefault.u32());
    drawIcon(dl, glyph, {pos.x + size * 0.5f, pos.y + size * 0.5f}, metrics().iconSize, iconCol);
    if (tooltip && hovered) ImGui::SetTooltip("%s", tooltip);
    return pressed;
}

namespace {
bool labeledButton(const char* id, const char* glyph, std::string_view label, ImVec2 size, ImU32 bg,
                   ImU32 bgHover, ImU32 border, ImU32 fg, bool disabled) {
    const ThemeMetrics& m = metrics();
    ImFont* font = fonts().semibold;
    const float fs = m.fontUi + 0.5f;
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

void drawLogo(ImDrawList* dl, ImVec2 pos, float size, ImU32 background) {
    const ThemeColors& c = colors();
    // "A" mark: accent triangle with a light crossbar (logo.crossbar).
    dl->AddTriangleFilled({pos.x + size * 0.5f, pos.y}, {pos.x, pos.y + size}, {pos.x + size, pos.y + size},
                          c.accent.u32());
    dl->AddTriangleFilled({pos.x + size * 0.5f, pos.y + size * 0.42f}, {pos.x + size * 0.28f, pos.y + size},
                          {pos.x + size * 0.72f, pos.y + size}, background);
    dl->AddLine({pos.x + size * 0.18f, pos.y + size * 0.74f}, {pos.x + size * 0.82f, pos.y + size * 0.74f},
                c.logoCrossbar.u32(), 2.0f);
}


bool primaryButton(const char* id, const char* glyph, std::string_view label, ImVec2 size) {
    const ThemeColors& c = colors();
    return labeledButton(id, glyph, label, size, c.accent.u32(), lighten(c.accent.u32(), 0.08f), 0,
                         c.onAccent.u32(), false);
}

bool secondaryButton(const char* id, const char* glyph, std::string_view label, ImVec2 size, bool disabled) {
    const ThemeColors& c = colors();
    return labeledButton(id, glyph, label, size, c.bgTabActive.u32(), c.bgHover.u32(), c.borderControl.u32(),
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
    if (hovered) dl->AddRectFilled(pos, max, c.bgHover.u32(), m.radiusButton);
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
            dl->AddRectFilled({sp.x + 4.0f, smax.y - 2.0f}, {smax.x - 4.0f, smax.y}, c.accent.u32(), 1.0f);
        } else if (hovered) {
            dl->AddRectFilled(sp, smax, c.bgHover.u32(), m.radiusInput);
        }
        ImFont* font = on ? fonts().semibold : fonts().regular;
        const float fs = fontSize > 0.0f ? fontSize : m.fontUi + 0.5f;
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

bool checkbox(const char* id, bool& value) {
    const ThemeColors& c = colors();
    const float size = metrics().checkboxSize;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {size, size});
    if (pressed) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + size, pos.y + size};
    if (value) {
        dl->AddRectFilled(pos, max, c.accent.u32(), metrics().radiusSmall);
        // check mark
        const float s = size;
        dl->AddPolyline(std::array{ImVec2{pos.x + s * 0.25f, pos.y + s * 0.52f}, ImVec2{pos.x + s * 0.43f, pos.y + s * 0.70f},
                                   ImVec2{pos.x + s * 0.76f, pos.y + s * 0.32f}}
                            .data(),
                        3, c.onAccent.u32(), 2.0f);
    } else {
        dl->AddRectFilled(pos, max, c.bgInput.u32(), metrics().radiusSmall);
        dl->AddRect(pos, max, c.borderDashed.u32(), metrics().radiusSmall);
    }
    return pressed;
}

void keycap(std::string_view label) {
    const ThemeColors& c = colors();
    ImFont* font = fonts().mono;
    const float fs = metrics().fontMono - 0.5f;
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
    const float fs = metrics().fontCaption - 0.5f;
    const ImVec2 ts = textSize(font, fs, label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size{ts.x + 12.0f, ts.y + 6.0f};
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, bg, metrics().radiusChip);
    drawText(dl, font, fs, {pos.x + 6.0f, pos.y + 3.0f}, fg, label);
}

bool dragFloat(const char* id, float* v, float speed, float lo, float hi, const char* format, ImGuiSliderFlags flags) {
    const ImGuiID gid = ImGui::GetID(id);
    const bool typing = ImGui::TempInputIsActive(gid); // double-click / Ctrl+click text entry
    if (!typing) ImGui::PushStyleColor(ImGuiCol_Text, 0);
    const bool changed = ImGui::DragFloat(id, v, speed, lo, hi, format, flags);
    if (!typing) {
        ImGui::PopStyleColor();
        char buf[64];
        ImGui::DataTypeFormatString(buf, sizeof(buf), ImGuiDataType_Float, v, format);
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

bool searchField(const char* id, char* buffer, int bufferSize, const char* hint, float width, float height,
                 const char* key) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{pos.x + width, pos.y + height};
    dl->AddRectFilled(pos, max, c.bgInput.u32(), m.radiusButton);
    dl->AddRect(pos, max, c.borderControl.u32(), m.radiusButton);
    drawIcon(dl, icons::kSearch, {pos.x + 15.0f, pos.y + height * 0.5f}, m.iconSize - 1.0f, c.textMuted.u32());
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
    const float fs = m.fontUi + 0.5f;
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

bool beginDialog(const char* name, bool* open, ImGuiWindowFlags flags, bool closeButton) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, m.radiusDialog);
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

} // namespace ayana::editor::ui
