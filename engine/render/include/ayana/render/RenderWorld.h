#pragma once

#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/render/Sprite.h"

namespace ayana::render {
struct GpuMesh;
}

#include <vector>

namespace ayana::render {

AYANA_ENUM()
enum class MeshId : u32 { None = 0, Cube = 1, Sphere = 2 };

AYANA_STRUCT()
struct Material {
    AYANA_FIELD(Color)
    math::vec3 baseColor{0.8f, 0.8f, 0.8f};
    AYANA_FIELD(Min = 0, Max = 1)
    float metallic = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1)
    float roughness = 0.5f;
};

struct DrawItem {
    MeshId mesh = MeshId::None;
    const GpuMesh* gpuMesh = nullptr; // an uploaded mesh (e.g. from ModelCache); overrides `mesh`
    math::mat4 model;
    Material material;
};

struct DirectionalLight {
    math::vec3 direction{-0.4f, -1.0f, -0.3f}; // direction light travels
    math::vec3 color{1.0f, 0.96f, 0.9f};
    float intensity = 3.0f;
};

// Everything the renderer needs for one view, produced by the scene each
// frame. The renderer never sees scene/entity types (render sits below scene).
struct RenderWorld {
    std::vector<DrawItem> draws;
    std::vector<SpriteDraw> sprites; // 2D sprites (also drawn as world-space quads in 3D)
    DirectionalLight sun;
    math::vec3 skyAmbient{0.22f, 0.28f, 0.38f};
    math::vec3 groundAmbient{0.10f, 0.09f, 0.08f};
    bool drawGrid = true;
    bool drawSky = true;
    math::vec3 clearColor{0.1f, 0.1f, 0.12f}; // linear; visible when drawSky is false (and in 2D)
    math::vec4 gridColor2D{0.55f, 0.62f, 0.75f, 0.55f}; // 2D grid lines (rgb, opacity)
    float gridCell2D = 1.0f;                            // 2D grid cell size in world units
    float time = 0.0f;

    void clear() {
        draws.clear();
        sprites.clear();
    }
};

} // namespace ayana::render
