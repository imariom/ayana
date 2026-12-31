#pragma once

#include "ayana/render/Font.h"

#include <span>

namespace ayana::render {

// layoutText for text that plain placing isn't enough for (D-441). `fonts` isn't empty.
TextLayout shapeText(std::span<const Font* const> fonts, std::string_view utf8, const TextStyle& style, math::vec2 box);

} // namespace ayana::render
