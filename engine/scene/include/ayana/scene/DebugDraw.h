#pragma once

// Debug shapes scripts draw (M3-G step 14, D-186): lines, boxes, circles and text in world space, for one frame or
// a few seconds. Each view (the player, the editor's Game and Scene views) draws them through its own camera, so
// lines stay a couple of screen pixels wide at any zoom or distance. A 2D view ignores their z (TODO 2.11).

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/render/Camera.h"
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
    // `onTop`: in 3D it shows through what's in front of it.
    void line(math::vec3 a, math::vec3 b, math::vec4 color, double until, bool onTop = false);
    void box(math::vec3 center, math::vec2 size, float degrees, math::vec4 color, double until); // flat, as the circle is
    void circle(math::vec3 center, float radius, math::vec4 color, double until);
    void cube(math::vec3 center, math::vec3 size, math::quat rotation, math::vec4 color, double until, bool onTop = false);
    void sphere(math::vec3 center, float radius, math::vec4 color, double until, bool onTop = false); // three circles
    void text(math::vec3 at, std::string text, math::vec4 color, double until);
    void expire(double now); // drops what is over by `now`
    void clear();
    usize count() const { return m_shapes; } // what was drawn: a box is one, its four lines aren't four

    // Adds the shapes to `world` for a 2D view: lines as sprites on top of the scene, text as UI quads at the
    // projected point. Without the texture cache's white texture nothing is drawn; without fonts, no text.
    void emit(render::RenderWorld& world, const render::Camera2D& camera, math::vec2 viewportPixels, float density,
              render::TextureCache* textures, render::FontCache* fonts) const;
    // The same for a 3D view.
    void emit(render::RenderWorld& world, const render::Camera& camera, math::vec2 viewportPixels, float density,
              render::FontCache* fonts) const;

    static constexpr usize kMaxShapes = 20000; // a runaway loop can't take all the memory: the oldest go first

private:
    struct Line {
        math::vec3 a, b;
        math::vec4 color;
        double until;
        bool onTop = false;
    };
    struct Text {
        math::vec3 at;
        std::string text;
        math::vec4 color;
        double until;
    };
    std::vector<Line> m_lines;
    std::vector<Text> m_texts;
    usize m_shapes = 0;
    std::vector<std::pair<double, usize>> m_shapeLines; // per shape: its until and how many lines it has
    void addShape(double until, usize lines);
    void ring(math::vec3 center, math::vec3 x, math::vec3 y, math::vec4 color, double until, bool onTop);
};

} // namespace ayana::scene
