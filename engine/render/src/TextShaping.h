#pragma once

#include "ayana/render/Font.h"

#include <span>

namespace ayana::render {

// layoutText for text that plain placing isn't enough for (D-441). `fonts` isn't empty.
TextLayout shapeText(std::span<const Font* const> fonts, std::string_view utf8, const TextStyle& style, math::vec2 box);

// Whether a font has glyphs in colors of its own (D-442), and one of them; empty if that glyph isn't.
bool hasColorGlyphs(hb_font_t* font);
Font::Bitmap colorGlyph(hb_font_t* font, u32 glyph, float px);

// Part of an emoji that began before it: what a joiner adds, and the second letter of a flag.
bool joinsPrevious(std::span<const u32> text, usize i);

} // namespace ayana::render
