// Material files (TODO 0.9, D-238): what they say, and how textures are made ready for them. No GPU.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/render/MaterialAsset.h>
#include <ayana/rhi/Types.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ayana;
using render::MaterialAsset;
using render::MaterialBlend;
namespace fs = std::filesystem;

TEST_CASE("materials: a file reads back as it was written") {
    MaterialAsset m;
    m.baseColor = {0.25f, 0.5f, 0.1f};
    m.baseColorTexture = "Textures/old bricks.png";
    m.metallic = 1.0f;
    m.roughness = 0.35f;
    m.metallicRoughnessTexture = "Textures/mr.png";
    m.normalTexture = "Textures/n.png";
    m.normalStrength = 1.5f;
    m.occlusionTexture = "Textures/ao.png";
    m.occlusionStrength = 0.5f;
    m.emissive = {1, 0.5f, 0};
    m.emissiveStrength = 8.0f;
    m.emissiveTexture = "Textures/glow.png";
    m.tiling = {4, -2};
    m.blend = MaterialBlend::Cutout;
    m.opacity = 0.75f;
    m.cutoff = 0.2f;
    m.doubleSided = true;
    std::vector<std::string> errors;
    CHECK(render::parseMaterial(render::writeMaterial(m, nullptr), nullptr, errors) == m);
    CHECK(render::parseMaterial(render::writeMaterial({}, nullptr), nullptr, errors) == MaterialAsset{});
    CHECK(render::parseMaterial("", nullptr, errors) == MaterialAsset{});
    CHECK(errors.empty());
}

TEST_CASE("materials: mistakes are named, and the rest still counts") {
    std::vector<std::string> errors;
    const MaterialAsset m = render::parseMaterial("# mine\r\nbase_color = 1 0\nroughness = 0.2\r\nmetallic = 3\nblend = glass\n\n"
                                                  "double_sided = yes\nshiny = 1\ncutoff = 0.5 0.5\nopacity = nan\nemissive = 1 2 3",
                                                  nullptr, errors);
    CHECK(m.roughness == 0.2f);
    CHECK(m.emissive == math::vec3{1, 2, 3});
    CHECK(m.baseColor == MaterialAsset{}.baseColor);
    CHECK(m.metallic == 0.0f);
    REQUIRE(errors.size() == 7);
    CHECK(errors[0] == "line 2: base_color is 3 numbers from 0 to 1000");
    CHECK(errors[1] == "line 4: metallic is a number from 0 to 1");
    CHECK(errors[2] == "line 5: blend is opaque, cutout, transparent or additive");
    CHECK(errors[4] == "line 8: unknown setting 'shiny'");
}

TEST_CASE("materials: a texture is found again after it moved") {
    const fs::path root = fs::temp_directory_path() / "ayana_material_test";
    fs::remove_all(root);
    fs::create_directories(root / "Textures");
    std::ofstream(root / "Textures" / "a.png") << "not really a picture";
    assets::AssetDatabase database;
    REQUIRE(database.open(root));
    MaterialAsset m;
    m.baseColorTexture = "Textures/a.png";
    const std::string text = render::writeMaterial(m, &database);
    CHECK(text.find("@" + database.guidOf("Textures/a.png").toString() + " Textures/a.png") != std::string::npos);
    fs::create_directories(root / "Walls");
    fs::rename(root / "Textures" / "a.png", root / "Walls" / "b c.png");
    fs::rename(root / "Textures" / "a.png.meta", root / "Walls" / "b c.png.meta");
    (void)database.refresh();
    std::vector<std::string> errors;
    CHECK(render::parseMaterial(text, &database, errors).baseColorTexture == "Walls/b c.png");
    CHECK(render::parseMaterial(text, nullptr, errors).baseColorTexture == "Textures/a.png"); // all it can say
    CHECK(errors.empty());
    fs::remove_all(root);
}

TEST_CASE("mip levels: one after the other, down to one pixel") {
    assets::ImageData image{5, 3, {}};
    for (int i = 0; i < 15; ++i) image.rgba.insert(image.rgba.end(), {static_cast<u8>(i % 2 ? 255 : 0), 100, 0, 255});
    const std::vector<u8> chain = assets::mipChain(image, false);
    CHECK(chain.size() == rhi::textureDataSize({.width = 5, .height = 3, .mipLevels = rhi::maxMipLevels(5, 3)}));
    CHECK(std::vector<u8>(chain.begin(), chain.begin() + 60) == image.rgba);
    CHECK(chain[60] == 128); // half of each, as data
    CHECK(chain[61] == 100);
    CHECK(assets::mipChain(image, true)[60] == 188); // as light, which is brighter
    CHECK(assets::mipChain({1, 1, {1, 2, 3, 4}}, true) == std::vector<u8>{1, 2, 3, 4});
}
