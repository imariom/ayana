#include "ayana/scene/SampleScenes.h"

#include <cmath>

namespace ayana::scene {

using namespace math;

Scene makeShowcase3D() {
    Scene s("Showcase3D");
    const EntityId cam = s.create("Main Camera");
    {
        Entity& e = *s.get(cam);
        e.camera = CameraComponent{};
        e.transform.position = {4.2f, 2.6f, 5.4f};
        const vec3 d = normalize(vec3{0.0f, 0.6f, 0.0f} - e.transform.position);
        e.transform.rotation = quat::fromEuler({std::asin(d.y), std::atan2(-d.x, -d.z), 0.0f});
    }
    const EntityId sun = s.create("Directional Light");
    s.get(sun)->light = Light{};
    s.get(sun)->transform.position = {0.0f, 5.0f, 0.0f};
    s.get(sun)->transform.rotation = quat::fromEuler({radians(-48.0f), radians(35.0f), 0.0f});

    const EntityId cube = s.create("Cube");
    {
        Entity& e = *s.get(cube);
        e.transform.position = {0.0f, 0.75f, 0.0f};
        e.transform.scale = {1.5f, 1.5f, 1.5f};
        MeshRenderer mr;
        mr.material.baseColor = {0.80f, 0.42f, 0.22f};
        mr.material.roughness = 0.38f;
        e.meshRenderer = mr;
        e.rotator = Rotator{.axis = {0.25f, 1.0f, 0.1f}, .degreesPerSecond = 35.0f};
    }
    const EntityId sphere = s.create("Sphere");
    {
        Entity& e = *s.get(sphere);
        e.transform.position = {2.1f, 0.5f, -0.8f};
        MeshRenderer mr;
        mr.mesh = render::MeshId::Sphere;
        mr.material.baseColor = {0.9f, 0.9f, 0.92f};
        mr.material.metallic = 1.0f;
        mr.material.roughness = 0.25f;
        e.meshRenderer = mr;
    }
    const EntityId props = s.create("Props");
    auto model = [&](const char* name, const char* path, vec3 pos, float scale, float yawDeg) {
        const EntityId id = s.create(name, props);
        Entity& e = *s.get(id);
        e.transform.position = pos;
        e.transform.scale = {scale, scale, scale};
        e.transform.rotation = quat::fromAxisAngle({0, 1, 0}, radians(yawDeg));
        MeshRenderer mr;
        mr.model = path;
        mr.material.baseColor = {1, 1, 1};
        e.meshRenderer = mr;
    };
    model("Tree", "Models/tree.gltf", {-2.2f, 0.0f, 0.6f}, 1.6f, 0.0f);
    model("Tree (1)", "Models/tree.gltf", {-3.0f, 0.0f, -1.2f}, 1.2f, 40.0f);
    model("Tree (2)", "Models/tree.gltf", {3.4f, 0.0f, -2.6f}, 1.4f, 75.0f);
    model("Rock", "Models/rock.glb", {1.9f, 0.0f, 1.2f}, 1.0f, 25.0f);
    model("Rock (1)", "Models/rock.glb", {-1.0f, 0.0f, 2.2f}, 0.6f, 140.0f);
    return s;
}

Scene makePlatformer() {
    Scene s = Scene::makeDefault();
    return s;
}

} // namespace ayana::scene
