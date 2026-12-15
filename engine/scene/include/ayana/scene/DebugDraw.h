#pragma once

// Debug shapes scripts draw (M3-G step 14, D-186): lines, boxes, circles and text in world space, for one frame or
// a few seconds. Each view (the player, the editor's Game and Scene views) draws them through its own 2D camera, so
// lines stay a couple of screen pixels wide at any zoom.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/render/Camera2D.h"

#include <string>
#include <vector>

namespace ayana::render {
class FontCache;
class TextureCache;
struct RenderWorld;
} // namespace ayana::render

namespace ayana::scene {

class DebugDraw {
public:
    // `until`: the time (the caller's clock) after which a shape is gone; a shape added for one frame has the time
    // it was added, and goes at the next expire() with a later time.
    void line(math::vec2 a, math::vec2 b, math::vec4 color, double until);
    void box(math::vec2 center, math::vec2 size, float degrees, math::vec4 color, double until);
    void circle(math::vec2 center, float radius, math::vec4 color, double until);
    void text(math::vec2 at, std::string text, math::vec4 color, double until);
    void expire(double now); // drops what is over by `now`
    void clear();
    usize count() const { return m_shapes; } // what was drawn: a box is one, its four lines aren't four

    // Adds the shapes to `world` for a 2D view: lines as sprites on top of the scene, text as UI quads at the
    // projected point. Without the texture cache's white texture nothing is drawn; without fonts, no text.
    void emit(render::RenderWorld& world, const render::Camera2D& camera, math::vec2 viewportPixels, float density,
              render::TextureCache* textures, render::FontCache* fonts) const;

    static constexpr usize kMaxShapes = 20000; // a runaway loop can't take all the memory: the oldest go first

private:
    struct Line {
        math::vec2 a, b;
        math::vec4 color;
        double until;
    };
    struct Text {
        math::vec2 at;
        std::string text;
        math::vec4 color;
        double until;
    };
    std::vector<Line> m_lines;
    std::vector<Text> m_texts;
    usize m_shapes = 0;
    std::vector<std::pair<double, usize>> m_shapeLines; // per shape: its until and how many lines it has
    void addShape(double until, usize lines);
};

} // namespace ayana::scene
