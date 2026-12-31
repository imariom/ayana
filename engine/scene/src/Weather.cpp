#include "ayana/scene/Weather.h"

#include "Roofs2D.h"
#include "SnowTracks.h"
#include "ayana/scene/Sprites.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using math::vec2;
using math::vec3;
using math::vec4;
using Now = WeatherState::Now;

namespace {
float between(float a, float b, float x) { // 0 up to a, 1 from b, smoothly
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
float mix(float a, float b, float t) { return a + (b - a) * t; }
vec3 mix(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
float light(vec3 c) { return c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f; }
vec3 gray(vec3 c, float how) { return mix(c, vec3{0.93f, 0.98f, 1.06f} * light(c), how); }

Now mix(const Now& a, const Now& b, float t) {
    return {.clouds = mix(a.clouds, b.clouds, t), .dark = mix(a.dark, b.dark, t), .fog = mix(a.fog, b.fog, t), .rain = mix(a.rain, b.rain, t), .snow = mix(a.snow, b.snow, t),
            .wind = mix(a.wind, b.wind, t), .gusts = mix(a.gusts, b.gusts, t), .storm = mix(a.storm, b.storm, t)};
}

float chance(u32& seed) { // 0 to 1
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 16777216.0f;
}

vec3 rainWay(const Weather& w) { return {w.wind.x * w.state.now.wind * 0.6f, -13.0f, w.wind.z * w.state.now.wind * 0.6f}; }
vec3 snowWay(const Weather& w) { return {w.wind.x * w.state.now.wind * 0.35f, -1.4f, w.wind.z * w.state.now.wind * 0.35f}; }

// Goes on by a step, around the box that rain and snow fall in, so that the numbers stay small.
vec3 goOn(vec3 come, vec3 step) {
    const vec3 box = render::kWeatherBox, c = come + step;
    return {c.x - std::floor(c.x / box.x) * box.x, c.y - std::floor(c.y / box.y) * box.y, c.z - std::floor(c.z / box.z) * box.z};
}
} // namespace

Now weatherOf(WeatherKind kind, float strength) {
    const Now clear{.clouds = 0.0f, .dark = 0.0f, .fog = 0.0f, .rain = 0.0f, .snow = 0.0f, .wind = 1.0f, .gusts = 0.4f, .storm = 0.0f};
    Now k = clear;
    switch (kind) {
    case WeatherKind::Clear: break;
    case WeatherKind::Cloudy: k.clouds = 0.62f, k.dark = 0.2f, k.wind = 1.2f; break;
    case WeatherKind::Overcast: k.clouds = 1.0f, k.dark = 0.65f, k.fog = 0.002f; break;
    case WeatherKind::Fog: k.clouds = 0.9f, k.dark = 0.6f, k.fog = 0.05f, k.wind = 0.3f, k.gusts = 0.2f; break;
    case WeatherKind::Rain: k.clouds = 1.0f, k.dark = 0.75f, k.fog = 0.007f, k.rain = 0.6f, k.wind = 1.5f, k.gusts = 0.6f; break;
    case WeatherKind::Storm: k.clouds = 1.0f, k.dark = 0.9f, k.fog = 0.013f, k.rain = 1.0f, k.wind = 3.5f, k.gusts = 1.0f, k.storm = 1.0f; break;
    case WeatherKind::Snow: k.clouds = 1.0f, k.dark = 0.45f, k.fog = 0.012f, k.snow = 0.8f, k.wind = 0.8f; break;
    }
    return mix(clear, k, std::clamp(strength, 0.0f, 1.0f));
}

vec3 wayToSun(const Weather& w) {
    // It rises at 6, is highest at 12 and sets at 18: a circle that leans, as high as Noon Height at its top.
    const float a = (w.hour - 6.0f) / 12.0f * math::kPi, high = math::radians(std::clamp(w.noonHeight, 1.0f, 90.0f)), turn = math::radians(w.sunTurn);
    const vec3 d{std::cos(a), std::sin(a) * std::sin(high), std::sin(a) * std::cos(high)};
    return math::normalize(vec3{d.x * std::cos(turn) + d.z * std::sin(turn), d.y, d.z * std::cos(turn) - d.x * std::sin(turn)});
}

float daylightAt(const Weather& w) { return between(-0.1f, 0.3f, wayToSun(w).y); }

void updateWeather(Weather& w, float dt, bool simulate, bool falls) {
    WeatherState& s = w.state;
    const Now to = weatherOf(w.kind, w.strength);
    dt = std::max(dt, 0.0f);
    const float wetTo = to.rain > 0.0f ? 1.0f : 0.0f, whiteTo = to.snow > 0.0f ? 1.0f : 0.0f;
    if (!simulate || !s.started) {
        s.now = s.from = s.to = to;
        s.t = 1.0f;
        s.wet = wetTo;
        s.white = whiteTo;
        s.flashIn = 2.0f;
        s.flash = 0.0f;
        s.started = simulate;
    } else {
        if (!(s.to == to)) { // from what it is now, which may be halfway to something else
            s.from = s.now;
            s.to = to;
            s.t = 0.0f;
        }
        s.t = w.changeTime > 0.0f ? std::min(s.t + dt / w.changeTime, 1.0f) : 1.0f;
        s.now = mix(s.from, s.to, s.t);
        if (w.dayLength > 0.0f) {
            w.hour += dt / (w.dayLength * 60.0f) * 24.0f;
            w.hour -= std::floor(w.hour / 24.0f) * 24.0f;
        }
        // What falls soaks the ground or covers it, the sooner the more of it there is. Then it dries, and melts to water first.
        const float soak = std::max(w.soakTime, 0.01f), dry = std::max(w.dryTime, 0.01f);
        if (s.now.snow > 0.02f) s.white = std::min(s.white + dt / soak * s.now.snow, 1.0f);
        else s.white = std::max(s.white - dt / dry * (s.now.rain > 0.02f ? 3.0f : 1.0f), 0.0f);
        const bool melts = s.white > 0.0f && s.now.snow <= 0.02f;
        if (s.now.rain > 0.02f) s.wet = std::min(s.wet + dt / soak * s.now.rain, 1.0f);
        else if (melts) s.wet = std::min(s.wet + dt / dry, 0.6f);
        else s.wet = std::max(s.wet - dt / dry, 0.0f);

        s.flash = std::max(s.flash - dt * 5.0f, 0.0f);
        if (w.lightning && s.now.storm > 0.3f) {
            s.flashIn -= dt * s.now.storm;
            if (s.flashIn <= 0.0f) { // often two or three, close together
                s.flash = 0.6f + 0.4f * chance(s.seed);
                s.flashIn = chance(s.seed) < 0.45f ? 0.1f + 0.1f * chance(s.seed) : 3.0f + 9.0f * chance(s.seed);
            }
        }
    }
    if (falls) {
        s.rainCome = goOn(s.rainCome, rainWay(w) * dt);
        s.snowCome = goOn(s.snowCome, snowWay(w) * dt);
    }
    w.daylight = daylightAt(w);
    w.raining = s.now.rain;
    w.snowing = s.now.snow;
    w.wetness = std::max(s.wet, std::clamp(w.wetGround, 0.0f, 1.0f));
    w.whiteness = std::max(s.white, std::clamp(w.snowOnGround, 0.0f, 1.0f));
    w.flash = s.flash;
}

void updateTracks(Weather& w, const Scene& scene, float dt, bool simulate) {
    if (!simulate || w.trackDepth <= 0.0f || w.whiteness <= 0.02f) { // no snow, no tracks: the next snow starts afresh
        w.state.tracks.reset();
        return;
    }
    if (!w.state.tracks) w.state.tracks = std::make_shared<SnowTracks>();
    w.state.tracks->update(scene, std::min(w.trackDepth, 1.0f), std::max(dt, 0.0f) * w.state.now.snow / std::max(w.trackTime, 1.0f));
}

void updateRoofs(Weather& w, const Scene& scene, float dt) {
    const Now& n = w.state.now;
    bool flat = false;
    if (w.view2D == WeatherView::Side && (n.rain > 0.0f || n.snow > 0.0f || w.wetness > 0.0f || w.whiteness > 0.0f))
        for (const EntityId id : scene.all())
            if (const CameraComponent* c = scene.get<CameraComponent>(id); c && c->mode == CameraComponent::Mode::Orthographic2D && (flat = true)) break;
    if (!flat) {
        w.state.roofs.reset();
        return;
    }
    if (!w.state.roofs) w.state.roofs = std::make_shared<Roofs2D>();
    w.state.roofs->update(scene, dt);
}

void applyWeather2D(const Weather& w, render::RenderWorld& out, const vec4* seen) {
    const Now& n = w.state.now;
    const float up = wayToSun(w).y, day = daylightAt(w), low = std::exp(-std::pow((up - 0.03f) / 0.15f, 2.0f)), cover = n.dark;
    const vec3 light = mix(mix(vec3{0.13f, 0.18f, 0.38f}, vec3{1, 1, 1}, day), vec3{1.0f, 0.62f, 0.42f}, low * 0.65f);
    const vec3 under = mix(vec3{1, 1, 1}, vec3{0.56f, 0.62f, 0.72f}, cover); // clouds
    const float bolt = w.state.flash * w.state.flash;
    out.ambient2D = out.ambient2D * light * under + vec3{0.5f, 0.58f, 0.8f} * bolt;

    const i64 order = drawOrder(out.sortingLayers, w.sortingLayer, w.order, 0.0f).order;
    if (n.fog > 0.0f) {
        render::Haze2DDraw mist;
        mist.color = {0.62f, 0.68f, 0.76f, 1.0f - std::exp(-n.fog * 13.0f)};
        mist.patches = 0.45f;
        mist.patchSize = 7.0f * std::max(w.size2D, 0.05f);
        mist.drift = {w.wind.x * n.wind * 0.15f, 0.0f};
        mist.order = order;
        out.haze2D.push_back(mist);
    }

    render::Weather2DDraw& d = out.weather2D;
    d = {.wet = w.wetness, .white = w.whiteness, .rain = seen ? n.rain : 0.0f, .snow = seen ? n.snow : 0.0f, .size = std::max(w.size2D, 0.05f), .above = w.view2D == WeatherView::Above};
    const vec3 rain = rainWay(w), snow = snowWay(w);
    d.rainCome = {w.state.rainCome.x, w.state.rainCome.y};
    d.snowCome = {w.state.snowCome.x, w.state.snowCome.y};
    d.rainLean = -rain.x / rain.y;
    d.snowLean = -snow.x / snow.y;
    d.order = order;
    d.groundOrder = drawOrder(out.sortingLayers, w.sortingLayer, w.groundOrder, 0.0f).order;
    if (seen && w.state.roofs && !d.above) w.state.roofs->draw(d, *seen);
}

void applyWeather(const Weather& w, render::RenderWorld& out) {
    const Now& n = w.state.now;
    const vec3 toSun = wayToSun(w);
    const float up = toSun.y, day = daylightAt(w), low = std::exp(-std::pow((up - 0.03f) / 0.15f, 2.0f)); // low: the sun is near the horizon
    render::Environment& e = out.environment;

    // The sky, from the scene's own by day to orange and to night; under clouds it's gray and even.
    const float horizonBefore = std::max(light(e.skyHorizon), 1e-3f);
    const vec3 warm = vec3{1.0f, 0.42f, 0.16f} * (horizonBefore * 0.9f);
    vec3 top = mix(vec3{0.004f, 0.007f, 0.018f}, e.skyTop, day), side = mix(vec3{0.010f, 0.016f, 0.034f}, e.skyHorizon, day);
    top = mix(top, vec3{0.14f, 0.12f, 0.24f} * horizonBefore * 1.6f, low * 0.45f);
    side = mix(side, warm, low * 0.6f);
    const float cover = std::max(n.dark, 0.0f);
    top = gray(mix(top, side, cover * 0.75f), cover) * (1.0f - cover * 0.45f);
    side = gray(side, cover) * (1.0f - cover * 0.4f);
    const float share = light(side) / horizonBefore; // of the day's brightness
    const vec3 bolt = vec3{0.55f, 0.62f, 0.85f} * (w.state.flash * w.state.flash);
    e.fogColor = mix(gray(e.fogColor, cover) * std::min(share, 1.2f), side, 0.6f) + bolt * 0.25f;
    e.skyTop = top + bolt * 0.5f;
    e.skyHorizon = side + bolt * 0.35f;
    e.skyGround = gray(e.skyGround, cover) * std::min(share, 1.2f);
    e.clouds = std::max(e.clouds, n.clouds);
    e.cloudColor = gray(mix(vec3{0.016f, 0.02f, 0.034f}, e.cloudColor, day), cover) * (1.0f - cover * 0.55f);
    e.cloudColor = mix(e.cloudColor, warm * 0.8f, low * 0.4f * (1.0f - cover)) + bolt * 0.8f;
    e.fogDensity += n.fog;
    e.sunGlow *= 1.0f - cover;
    e.sunShafts *= 1.0f - cover;
    const float dim = mix(0.02f, 1.0f, day) * (1.0f - cover * 0.45f);
    e.pictureStrength *= dim;
    e.pictureLight *= mix(0.05f, 1.0f, day) * (1.0f - cover * 0.3f);
    const float around = mix(0.075f, 1.0f, day) * (1.0f - cover * 0.2f);
    const vec3 night = mix(vec3{0.6f, 0.8f, 1.35f}, vec3{1.0f, 1.0f, 1.0f}, day), dusk = mix(vec3{1, 1, 1}, vec3{1.05f, 0.88f, 0.8f}, low);
    out.skyAmbient = gray(out.skyAmbient * night * dusk, cover) * around + bolt * 0.7f;
    out.groundAmbient = gray(out.groundAmbient * night * dusk, cover) * around + bolt * 0.3f;

    // The sun; after it has set, the moon from the other side. Between the two, neither lights anything, so nobody sees the change.
    const vec3 own = out.sun.color;
    const float through = 1.0f - std::max(cover * 0.97f, between(0.7f, 1.0f, n.clouds) * 0.95f); // of its light, through the clouds
    if (up > -0.02f) {
        out.sun.direction = toSun * -1.0f;
        out.sun.color = mix(own * vec3{1.0f, 0.42f, 0.14f}, own, between(0.0f, 0.4f, up)) * (between(-0.02f, 0.14f, up) * through);
    } else {
        out.sun.direction = toSun;
        out.sun.color = vec3{0.5f, 0.66f, 1.0f} * (0.07f * between(0.02f, 0.2f, -up) * through);
    }

    render::WeatherDraw& d = out.weather;
    d.wet = w.wetness;
    d.white = w.whiteness;
    d.rain = n.rain;
    d.snow = n.snow;
    d.stars = (1.0f - between(-0.2f, 0.02f, up)) * (1.0f - cover);
    d.rainWay = rainWay(w);
    d.snowWay = snowWay(w);
    d.rainCome = w.state.rainCome;
    d.snowCome = w.state.snowCome;
    d.trackDepth = 0.0f;
    d.tracks = {};
    if (w.state.tracks && w.whiteness > 0.0f) w.state.tracks->draw(d);

    for (render::FoliageDraw& f : out.foliage) { // the plants have this wind (D-368)
        f.wind = w.wind * n.wind;
        f.gusts = n.gusts;
    }
}

} // namespace ayana::scene
