#include <ayana/assets/Import.h>
#include <ayana/assets/Model.h>
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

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

TEST_CASE("models: clear coat, sheen and light that passes through come from the file, and survive the import cache") { // D-361
    const auto dir = std::filesystem::temp_directory_path() / "ayana_rich_model";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "rich.gltf");
        f << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
             R"("extensionsUsed":["KHR_materials_clearcoat","KHR_materials_sheen","KHR_materials_diffuse_transmission"],)"
             R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.5,0.5,0.25,1]},"extensions":{)"
             R"("KHR_materials_clearcoat":{"clearcoatFactor":0.75,"clearcoatRoughnessFactor":0.25},)"
             R"("KHR_materials_sheen":{"sheenColorFactor":[0.5,0.25,1],"sheenRoughnessFactor":0.5},)"
             R"("KHR_materials_diffuse_transmission":{"diffuseTransmissionFactor":0.5,"diffuseTransmissionColorFactor":[0.5,0.25,0.5]}}},{}],)"
             R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0},{"attributes":{"POSITION":0},"material":1}]}],)"
             R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],)"
             R"("bufferViews":[{"buffer":0,"byteLength":36}],)"
             R"("buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}]})";
    }
    std::string error;
    for (int time = 0; time < 2; ++time) { // the second from the cache
        const auto model = assets::importModel(dir / "rich.gltf", {}, dir / "cache", &error);
        REQUIRE_MESSAGE(model, error);
        REQUIRE(model->materials.size() >= 2);
        const assets::ModelMaterial& m = model->materials[0];
        CHECK(m.clearCoat == 0.75f);
        CHECK(m.coatRoughness == 0.25f);
        CHECK(m.sheen == math::vec3{0.5f, 0.25f, 1.0f});
        CHECK(m.sheenRoughness == 0.5f);
        CHECK(m.lightThrough == 0.5f);
        CHECK(m.throughColor == math::vec3{1.0f, 0.5f, 1.0f}); // a tint of the base color here
        CHECK(model->materials[1].clearCoat == 0.0f);
        CHECK(model->materials[1].lightThrough == 0.0f);
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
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

namespace {
// Two squares side by side in the XY plane, facing +Z, with the texture's top up. `mirrored`: the second one's picture is
// the first's, flipped, so they share the two vertices between them.
assets::ModelMesh squares(bool mirrored) {
    assets::ModelMesh m;
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 2; ++y) {
            const float u = mirrored && x == 2 ? 0.0f : static_cast<float>(x);
            m.vertices.push_back({{static_cast<float>(x), static_cast<float>(y), 0}, {0, 0, 1}, {u, 1.0f - static_cast<float>(y)}});
        }
    m.indices = {0, 2, 3, 0, 3, 1, 2, 4, 5, 2, 5, 3};
    return m;
}
} // namespace

TEST_CASE("tangents point along the texture, and the bitangent up it") {
    assets::ModelMesh m = squares(false);
    assets::generateTangents(m);
    CHECK(m.vertices.size() == 6); // nothing to split
    REQUIRE(m.tangents.size() == 6);
    for (const math::vec4& t : m.tangents) {
        CHECK(t.x == doctest::Approx(1.0f));
        CHECK(math::cross(math::vec3{0, 0, 1}, t.xyz()).y * t.w == doctest::Approx(1.0f));
    }
}

TEST_CASE("a vertex between a picture and its mirror image is split") {
    assets::ModelMesh m = squares(true);
    const assets::ModelMesh before = m;
    m.skin.resize(6);
    m.skin[2].joints[0] = 7;
    assets::generateTangents(m);
    CHECK(m.vertices.size() == 8);
    CHECK(m.tangents.size() == 8);
    REQUIRE(m.skin.size() == 8); // the other streams go with it
    REQUIRE(m.indices.size() == before.indices.size());
    for (usize i = 0; i < m.indices.size(); ++i) {
        const assets::ModelVertex &a = m.vertices[m.indices[i]], &b = before.vertices[before.indices[i]];
        CHECK(a.position == b.position); // the same triangles
        CHECK(a.uv == b.uv);
        CHECK(m.skin[m.indices[i]].joints[0] == (before.indices[i] == 2 ? 7 : 0));
        const math::vec4 t = m.tangents[m.indices[i]];
        CHECK(t.x == doctest::Approx(i < 6 ? 1.0f : -1.0f));
        CHECK(t.w == (i < 6 ? 1.0f : -1.0f));
    }
}

TEST_CASE("models: tangents and skin weights come from the file, and survive the import cache") {
    const auto dir = std::filesystem::temp_directory_path() / "ayana_streams";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto file = dir / "skinned.gltf";
    {
        std::ofstream bin(dir / "skinned.bin", std::ios::binary);
        const auto floats = [&](std::vector<float> v) { bin.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size() * 4)); };
        floats({0, 0, 0, 1, 0, 0, 0, 1, 0});          // positions: 36 bytes
        floats({0, 0, 1, 0, 0, 1, 0, 0, 1});          // normals: 36
        floats({0, 1, 1, 1, 0, 0});                   // uvs: 24
        floats({0, 1, 0, -1, 0, 1, 0, -1, 0, 1, 0, -1}); // tangents, not what the UVs would give: 48
        floats({1, 0, 0, 0, 0.5f, 1.5f, 0, 0, 0, 0, 0, 0}); // weights that don't add up: 48
        const u8 joints[12] = {1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0};
        bin.write(reinterpret_cast<const char*>(joints), 12);
    }
    const auto write = [&](const char* scale) {
        std::ofstream f(file);
        f << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0,1]}],"nodes":[{"mesh":0,"skin":0,"scale":)" << scale
          << R"(},{"mesh":1},{"name":"joint"},{"name":"joint2"}],"skins":[{"joints":[2,3]}],)"
             R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2,"TANGENT":3,"WEIGHTS_0":4,"JOINTS_0":5}}]},)"
             R"({"primitives":[{"attributes":{"POSITION":0,"NORMAL":1}}]}],)"
             R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},)"
             R"({"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},)"
             R"({"bufferView":3,"componentType":5126,"count":3,"type":"VEC4"},{"bufferView":4,"componentType":5126,"count":3,"type":"VEC4"},)"
             R"({"bufferView":5,"componentType":5121,"count":3,"type":"VEC4"}],)"
             R"("bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},)"
             R"({"buffer":0,"byteOffset":96,"byteLength":48},{"buffer":0,"byteOffset":144,"byteLength":48},{"buffer":0,"byteOffset":192,"byteLength":12}],)"
             R"("buffers":[{"byteLength":204,"uri":"skinned.bin"}]})";
    }; // closed
    write("[1,1,1]");
    std::string error;
    const auto check = [&](const std::optional<assets::ModelData>& model, float side) {
        REQUIRE_MESSAGE(model, error);
        REQUIRE(model->meshes.size() == 2); // the same material, but only one of them has a skin
        const assets::ModelMesh &plain = model->meshes[0], &skinned = model->meshes[1];
        CHECK(plain.skinIndex == -1);
        CHECK(plain.skin.empty());
        CHECK(plain.tangents.empty()); // no UVs
        CHECK(skinned.skinIndex == 0);
        REQUIRE(skinned.tangents.size() == 3);
        CHECK(skinned.tangents[0] == math::vec4{0, 1, 0, side});
        REQUIRE(skinned.skin.size() == 3);
        CHECK(skinned.skin[0].joints == std::array<u16, 4>{1, 0, 0, 0});
        CHECK(skinned.skin[0].weights == std::array<u16, 4>{65535, 0, 0, 0});
        CHECK(skinned.skin[1].weights[0] + skinned.skin[1].weights[1] == 65535);
        CHECK(skinned.skin[1].weights[0] == 16383);
        CHECK(skinned.skin[2].weights == std::array<u16, 4>{65535, 0, 0, 0}); // none at all: the first joint
    };
    check(assets::loadModel(file, &error), -1.0f);
    for (int again = 0; again < 2; ++again) check(assets::importModel(file, {}, dir / "Cache", &error), -1.0f); // the second from the cache
    write("[-1,1,1]"); // a mirrored node turns the bitangent's side around
    check(assets::loadModel(file, &error), 1.0f);
    std::filesystem::remove_all(dir);
}

TEST_CASE("a model in parts: its nodes keep their names, places and meshes") {
    std::string error;
    const auto parts = assets::loadModel(kModels / "tree.gltf", &error, assets::ModelForm::Parts);
    const auto whole = assets::loadModel(kModels / "tree.gltf", &error);
    REQUIRE_MESSAGE(parts, error);
    REQUIRE(whole);
    CHECK(whole->nodes.empty());
    REQUIRE(!parts->nodes.empty());
    CHECK(parts->triangleCount() == whole->triangleCount());
    // Putting the parts back together gives the model.
    std::vector<math::mat4> world;
    for (const assets::ModelNode& n : parts->nodes) {
        REQUIRE(n.parent < static_cast<i32>(world.size()));
        const math::mat4 local = math::trs(n.position, n.rotation, n.scale);
        world.push_back(n.parent < 0 ? local : world[static_cast<usize>(n.parent)] * local);
    }
    float top = 0.0f;
    for (const assets::ModelMesh& m : parts->meshes)
        for (const assets::ModelVertex& v : m.vertices) top = std::max(top, math::transformPoint(world[static_cast<usize>(m.node)], v.position).y);
    CHECK(top == doctest::Approx(whole->boundsMax.y));
}

TEST_CASE("a model in parts: names are made unique, and mirrored and turned nodes stay so") {
    const auto file = std::filesystem::temp_directory_path() / "ayana_parts.gltf";
    std::ofstream(file) << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"name":"Car","children":[1,2,3]},
        {"name":"Wheel","mesh":0,"translation":[1,2,3],"rotation":[0,0.70710678,0,0.70710678]},{"name":"Wheel","mesh":0,"scale":[-2,1,1]},
        {"mesh":0,"matrix":[0,0,-2,0, 0,3,0,0, 1,0,0,0, 4,5,6,1]}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],
        "bufferViews":[{"buffer":0,"byteLength":36}],
        "buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}]})";
    const auto model = assets::loadModel(file, nullptr, assets::ModelForm::Parts);
    REQUIRE(model);
    REQUIRE(model->nodes.size() == 4);
    CHECK(model->nodes[1].name == "Wheel");
    CHECK(model->nodes[2].name == "Wheel (1)");
    CHECK(model->nodes[3].name == "Part 4");
    CHECK(model->nodes[1].parent == 0);
    CHECK(model->meshes.size() == 3);
    const auto corner = [&](usize i) { // where the node puts (1, 0, 0)
        const assets::ModelNode& n = model->nodes[i];
        return math::transformPoint(math::trs(n.position, n.rotation, n.scale), {1, 0, 0});
    };
    CHECK(math::length(corner(1) - math::vec3{1, 2, 2}) < 1e-4f);
    CHECK(math::length(corner(2) - math::vec3{-2, 0, 0}) < 1e-4f);
    CHECK(math::length(corner(3) - math::vec3{4, 5, 4}) < 1e-4f);

    // Imported, at another scale, and kept.
    const auto cache = std::filesystem::temp_directory_path() / "ayana_parts_cache";
    std::filesystem::remove_all(cache);
    for (int i = 0; i < 2; ++i) {
        const auto big = assets::importModel(file, {.scale = 10.0f}, cache, nullptr, assets::ModelForm::Parts);
        REQUIRE(big);
        REQUIRE(big->nodes.size() == 4);
        CHECK(big->nodes[3].position.y == 50.0f);
        CHECK(big->nodes[2].name == "Wheel (1)");
        CHECK(big->meshes[0].node == 1);
        const auto whole = assets::importModel(file, {.scale = 10.0f}, cache); // the other form has a result of its own
        REQUIRE(whole);
        CHECK(whole->nodes.empty());
    }
    std::filesystem::remove_all(cache);
    std::filesystem::remove(file);
}
