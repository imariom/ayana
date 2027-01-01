#pragma once

#include <span>
#include <string_view>

namespace ayana::render {

// The shaders that come with the engine (TODO 5.4, D-355), written as a project's own are: shaders/styles/*.shader. A material's shader can be
// one, by its name ("engine:Outline"), and so can an object's material: then it keeps its own look, and the style goes on top.
struct Style {
    std::string_view path;  // "engine:Palette Swap"
    std::string_view text;  // the .shader file
    std::string_view about; // its first line
    bool sprite, mesh;      // what it draws
    std::string_view name() const { return path.substr(path.find(':') + 1); }
};
std::span<const Style> styles();
const Style* findStyle(std::string_view path); // null: not one
// What a Terrain is drawn with (D-367), "engine:Terrain", and one on which more than four layers were painted (D-468), "engine:Terrain Eight", which takes
// longer. findStyle() knows them too, but nobody picks them, so they aren't among styles().
const Style& terrainStyle(bool eight = false);

} // namespace ayana::render
