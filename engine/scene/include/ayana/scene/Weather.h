#pragma once

#include "ayana/render/RenderWorld.h"
#include "ayana/scene/Components.h"

// The time of day and the weather (TODO 5.18, D-369): what a Weather makes of the scene's sun, sky and fog.
namespace ayana::scene {

// How a kind of weather is, all of it: with `strength` below 1, part of the way from clear.
WeatherState::Now weatherOf(WeatherKind kind, float strength);

// Where the sun is at an hour: the way to it, which is below the horizon at night.
math::vec3 wayToSun(const Weather& w);
float daylightAt(const Weather& w); // 0 at night, 1 when the sun is well up

// A frame of it. `simulate`: the game runs, so time goes by; otherwise it's as set, all of it at once. `falls`: rain and snow move.
void updateWeather(Weather& w, float dt, bool simulate, bool falls);

class Scene;
// What walks and rolls through the snow leaves tracks (D-445), while the game runs.
void updateTracks(Weather& w, const Scene& scene, float dt, bool simulate);

// What keeps a 2D scene dry (D-447).
void updateRoofs(Weather& w, const Scene& scene, float dt);
// The 2D view's: its ambient light, and what falls. `seen`: what's to be seen of the world (left, bottom, right, top); without it nothing falls.
void applyWeather2D(const Weather& w, render::RenderWorld& out, const math::vec4* seen);

// Changes what the scene set, for this picture.
void applyWeather(const Weather& w, render::RenderWorld& out);

} // namespace ayana::scene
