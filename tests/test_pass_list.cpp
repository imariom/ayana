// The renderer's pass list (TODO 0.7, D-235): the state changes it works out, and the mistakes it finds. No GPU.
#include <ayana/render/PassList.h>
#include <doctest/doctest.h>

using namespace ayana;
using render::Pass;
using render::PassList;
using rhi::LoadOp;
using State = rhi::ResourceState;

namespace {
constexpr rhi::TextureHandle texture(u32 index) { return {index, 1}; }
constexpr rhi::TextureHandle kLight = texture(1), kScene = texture(2), kDepth = texture(3), kScreen = texture(4);

bool is(const rhi::TextureBarrier& b, rhi::TextureHandle t, State before, State after) {
    return b.texture == t && b.before == before && b.after == after;
}
} // namespace

TEST_CASE("pass list: states follow from what passes read and draw into") {
    PassList list;
    list.add({.name = "light", .color = {kLight, LoadOp::Clear}});
    list.add({.name = "scene", .reads = {kLight}, .color = {kScene, LoadOp::Clear}, .depth = {kDepth}});
    list.add({.name = "screen", .reads = {kScene}, .color = {kScreen, LoadOp::DontCare}});
    list.add({.name = "ui", .color = {kScreen, LoadOp::Load}});
    CHECK(list.problem() == "");
    const auto steps = list.barriers();
    REQUIRE(steps.size() == 5); // one for each pass, and one after the last
    REQUIRE(steps[0].size() == 1);
    CHECK(is(steps[0][0], kLight, State::Undefined, State::RenderTarget));
    REQUIRE(steps[1].size() == 3);
    CHECK(is(steps[1][0], kLight, State::RenderTarget, State::ShaderRead));
    CHECK(is(steps[1][1], kScene, State::Undefined, State::RenderTarget));
    CHECK(is(steps[1][2], kDepth, State::Undefined, State::DepthWrite));
    REQUIRE(steps[2].size() == 2);
    CHECK(is(steps[2][0], kScene, State::RenderTarget, State::ShaderRead));
    CHECK(is(steps[2][1], kScreen, State::Undefined, State::RenderTarget));
    // Drawn on top: what's there is kept, and waited for.
    REQUIRE(steps[3].size() == 1);
    CHECK(is(steps[3][0], kScreen, State::RenderTarget, State::RenderTarget));
    CHECK(steps[4].empty());
}

TEST_CASE("pass list: a texture read twice changes state once, and one that's cleared again forgets what it had") {
    PassList list;
    list.add({.name = "light", .color = {kLight, LoadOp::Clear}});
    list.add({.name = "a", .reads = {kLight}, .color = {kScene, LoadOp::Clear}});
    list.add({.name = "b", .reads = {kLight}, .color = {kScene, LoadOp::Clear}});
    const auto steps = list.barriers();
    CHECK(steps[1].size() == 2);
    REQUIRE(steps[2].size() == 1);
    CHECK(is(steps[2][0], kScene, State::Undefined, State::RenderTarget));
}

TEST_CASE("pass list: clearing one layer keeps those drawn before it") {
    PassList list;
    for (u32 layer = 0; layer < 3; ++layer)
        list.add({.name = "cascade", .color = {}, .depth = {.texture = kDepth, .store = rhi::StoreOp::Store, .layer = layer}});
    list.add({.name = "scene", .reads = {kDepth}, .color = {kScene, LoadOp::Clear}});
    CHECK(list.problem() == "");
    const auto steps = list.barriers();
    CHECK(is(steps[0][0], kDepth, State::Undefined, State::DepthWrite));
    CHECK(is(steps[1][0], kDepth, State::DepthWrite, State::DepthWrite));
    CHECK(is(steps[2][0], kDepth, State::DepthWrite, State::DepthWrite));
    CHECK(is(steps[3][0], kDepth, State::DepthWrite, State::ShaderRead));
}

TEST_CASE("pass list: a kept texture can be read at once, and gets its state back after a copy") {
    PassList list;
    list.keep(kLight, State::ShaderRead);
    list.add({.name = "copy", .copyTo = kLight});
    CHECK(list.problem() == "");
    auto steps = list.barriers();
    REQUIRE(steps.size() == 2);
    REQUIRE(steps[0].size() == 1);
    CHECK(is(steps[0][0], kLight, State::ShaderRead, State::CopyDst));
    REQUIRE(steps[1].size() == 1);
    CHECK(is(steps[1][0], kLight, State::CopyDst, State::ShaderRead));

    list.add({.name = "scene", .reads = {kLight}, .color = {kScene, LoadOp::Clear}});
    steps = list.barriers();
    CHECK(is(steps[1][0], kLight, State::CopyDst, State::ShaderRead));
    CHECK(steps[2].empty()); // it's already back
}

TEST_CASE("pass list: mistakes are found before anything is drawn") {
    const auto problem = [](std::vector<Pass> passes) {
        PassList list;
        for (Pass& p : passes) list.add(std::move(p));
        return list.problem();
    };
    const Pass scene{.name = "scene", .color = {kScene, LoadOp::Clear}, .depth = {kDepth}};
    CHECK(problem({scene}) == "");
    CHECK(problem({{.name = "bloom", .reads = {kLight}, .color = {kScene, LoadOp::Clear}}}) ==
          "bloom reads a texture that no pass before it wrote");
    CHECK(problem({{.name = "ui", .color = {kScreen, LoadOp::Load}}}) == "ui draws onto a texture that no pass before it wrote");
    CHECK(problem({scene, {.name = "bloom", .reads = {kScene}, .color = {kScene, LoadOp::Load}}}) == "bloom reads what it draws into");
    // Depth is gone after a pass, unless that pass keeps it.
    const Pass grid{.name = "grid", .color = {kScene, LoadOp::Load}, .depth = {kDepth, LoadOp::Load}};
    CHECK(problem({scene, grid}) == "grid uses depth that no pass before it kept");
    Pass keeps = scene;
    keeps.depth.store = rhi::StoreOp::Store;
    CHECK(problem({keeps, grid}) == "");
}
