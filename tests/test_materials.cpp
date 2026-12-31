// Material files (TODO 0.9, D-238): what they say, and how textures are made ready for them. No GPU.
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/render/MaterialAsset.h>
#include <ayana/render/ShaderAsset.h>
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
    m.clearCoat = 0.8f;
    m.coatRoughness = 0.1f;
    m.sheen = {0.5f, 0.25f, 1};
    m.sheenRoughness = 0.3f;
    m.lightThrough = 0.6f;
    m.throughColor = {1, 0.4f, 0.3f};
    m.throughDepth = 0.02f;
    m.rainDrops = 0.7f;
    CHECK(m.rich());
    CHECK_FALSE(MaterialAsset{}.rich());
    MaterialAsset window;
    window.rainDrops = 0.5f;
    CHECK(window.rich()); // the drops are in that shader only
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

TEST_CASE("shaders: a .shader file says what it draws and which settings it has") {
    std::vector<std::string> errors;
    const render::ShaderAsset s = render::parseShader("//@ sprite\n//@ float amount = 0.3 0 1  How much of it is gone\n//@ color edge = 1 0.5 0.1 Its glow\n"
                                                      "//@ vector drift = 0.1 0\n//@ toggle hard = on\n//@ texture noise raw Where it goes first\n//@ margin 4\n"
                                                      "// void vertex(inout Vertex v) isn't here\nvoid surface(inout Surface s) { s.alpha = settings.amount; }\n", errors);
    CHECK(errors.empty());
    CHECK(s.sprite);
    CHECK_FALSE(s.mesh);
    CHECK_FALSE(s.vertex);
    CHECK(s.margin == 4.0f);
    REQUIRE(s.settings.size() == 5);
    CHECK(s.settings[0].value.x == 0.3f);
    CHECK(s.settings[0].max == 1.0f);
    CHECK(s.settings[0].hint == "How much of it is gone");
    CHECK(s.settings[1].value.z == 0.1f);
    CHECK(s.settings[1].hint == "Its glow");
    CHECK(s.settings[2].value.y == 0.0f);
    CHECK(s.settings[3].value.x == 1.0f);
    CHECK(s.settings[4].raw);
    CHECK(s.settings[4].hint == "Where it goes first");

    const render::ShaderAsset wrong = render::parseShader("//@ sprite, sky\n//@ float\n//@ color c = 1\n//@ shine 3\n//@ float c\n", errors);
    CHECK(errors.size() == 6); // and there's no surface()
    CHECK(wrong.settings.size() == 1);
    errors.clear();
    const render::ShaderAsset both = render::parseShader("void vertex(inout Vertex v) {}\nfloat3 light(Light l) { return l.color; }\nvoid surface(inout Surface s) {}", errors);
    CHECK((errors.empty() && both.sprite && both.mesh && both.vertex && both.light));
}

TEST_CASE("shaders: a material keeps its shader and the settings it gives it") {
    render::MaterialAsset m;
    m.shader = "Shaders/fire.shader";
    m.settings = {{"amount", {0.25f, 0, 0, 0}, {}}, {"noise", {}, "Textures/noise 2.png"}};
    std::vector<std::string> errors;
    CHECK(render::parseMaterial(render::writeMaterial(m, nullptr), nullptr, errors) == m);
    const render::MaterialAsset read = render::parseMaterial("shader = a.shader\nset.edge = 1 0.5 0.1\nset.edge = 0 1 0\nset.noise = n.png\n", nullptr, errors);
    CHECK(errors.empty());
    REQUIRE(read.settings.size() == 2);
    CHECK(read.settings[0].value.y == 1.0f);
    CHECK(read.settings[1].texture == "n.png");
}
