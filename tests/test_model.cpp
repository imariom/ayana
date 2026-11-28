#include <ayana/assets/Model.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using namespace ayana;

namespace {
const std::filesystem::path kModels = std::filesystem::path(AYANA_SOURCE_DIR) / "samples/Sandbox/Assets/Models";
}

TEST_CASE("load a .gltf with a node hierarchy and two materials") {
    std::string error;
    const auto model = assets::loadModel(kModels / "tree.gltf", &error);
    REQUIRE_MESSAGE(model, error);
    REQUIRE(model->materials.size() == 2);
    CHECK(model->materials[0].name == "Bark");
    CHECK(model->materials[1].roughness == doctest::Approx(0.75f));
    REQUIRE(model->meshes.size() == 2); // one per material
    CHECK(model->meshes[0].material == 0);
    // Trunk: 6 sides x 3 triangles; leaves: 2 cones x 7 sides x 2 triangles.
    CHECK(model->meshes[0].indices.size() / 3 == 18);
    CHECK(model->meshes[1].indices.size() / 3 == 28);
    // The leaves node is translated up 0.45: the top of the second cone is at 0.45 + 0.45 + 0.65.
    CHECK(model->boundsMax.y == doctest::Approx(1.55f));
    CHECK(model->boundsMin.y == doctest::Approx(0.0f));
    for (const assets::ModelVertex& v : model->meshes[1].vertices) CHECK(math::length(v.normal) == doctest::Approx(1.0f));
}

TEST_CASE("load a binary .glb") {
    std::string error;
    const auto model = assets::loadModel(kModels / "rock.glb", &error);
    REQUIRE_MESSAGE(model, error);
    CHECK(model->meshes.size() == 1);
    CHECK(model->triangleCount() == 80); // icosphere, one subdivision
    CHECK(model->boundsMin.y > -0.4f);
}

TEST_CASE("normals are computed when missing; errors are reported") {
    // One triangle in the XY plane, no normals, no indices, no material.
    const auto dir = std::filesystem::temp_directory_path();
    const auto file = dir / "ayana_tri.gltf";
    {
        std::ofstream f(file);
        // 3 x vec3 float positions: (0,0,0) (1,0,0) (0,1,0), base64.
        f << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
             R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
             R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],)"
             R"("bufferViews":[{"buffer":0,"byteLength":36}],)"
             R"("buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}]})";
    }
    std::string error;
    const auto model = assets::loadModel(file, &error);
    REQUIRE_MESSAGE(model, error);
    REQUIRE(model->meshes.size() == 1);
    CHECK(model->materials.size() == 1); // the default material
    CHECK(model->meshes[0].vertices[0].normal.z == doctest::Approx(1.0f));

    CHECK_FALSE(assets::loadModel(dir / "ayana_missing.gltf", &error));
    CHECK(error.find("not found") != std::string::npos);
    {
        std::ofstream f(dir / "ayana_bad.gltf");
        f << "{ not json";
    }
    CHECK_FALSE(assets::loadModel(dir / "ayana_bad.gltf", &error));
}
