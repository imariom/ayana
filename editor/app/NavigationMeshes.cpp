#include "app/NavigationMeshes.h"

#include "app/EditorCommands.h"
#include "app/EditorContext.h"
#include "app/Theme.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>

namespace ayana::editor {

std::string buildNavigation(EditorContext& ctx, scene::EntityId id) {
    scene::NavigationMesh* nav = ctx.scene->get<scene::NavigationMesh>(id);
    if (!nav || !ctx.assets || !ctx.assetOps.writeText) return "no project is open";
    const auto start = std::chrono::steady_clock::now();
    std::string error;
    const std::vector<u8> file = scene::buildNavMesh(scene::levelTriangles(*ctx.scene, ctx.assets), *nav, ctx.scene->worldMatrix(id).cols[3].xyz(), &error);
    if (file.empty()) return error;
    std::string path = nav->file;
    if (path.empty()) {
        const std::filesystem::path scene(ctx.sceneFile);
        const std::string base = (ctx.assets->find("Scenes") ? "Scenes/" : "") + scene.stem().string();
        path = base + ".navmesh";
        for (int n = 2; ctx.assets->find(path); ++n) path = std::format("{} {}.navmesh", base, n);
    }
    ctx.commands->beginStep("Build Navigation Mesh");
    error = ctx.assetOps.writeText(path, std::string(file.begin(), file.end()), "Build Navigation Mesh");
    if (nav = ctx.scene->get<scene::NavigationMesh>(id); error.empty() && nav && nav->file != path) {
        nav->file = path;
        ctx.commands->markEdit();
    }
    ctx.commands->endStep();
    if (error.empty())
        log::info("Built {}: {:.0f} KB in {} ms", path, static_cast<double>(file.size()) / 1024.0,
                  std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return error;
}

namespace {
math::vec4 linear(const Color& c, float alpha) {
    const auto one = [](std::uint8_t v) { return std::pow(static_cast<float>(v) / 255.0f, 2.2f); };
    return {one(c.r), one(c.g), one(c.b), alpha};
}
} // namespace

void NavigationView::addTo(render::RenderWorld& world, const EditorContext& ctx) {
    const scene::NavigationMesh* nav = ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::NavigationMesh>(ctx.selected) : nullptr;
    const assets::AssetInfo* a = nav && ctx.assets && !nav->file.empty() ? ctx.assets->find(nav->file) : nullptr;
    if (!a) {
        m_path.clear();
        m_edges.clear();
        return;
    }
    if (m_path != a->path || m_revision != a->revision) {
        m_path = a->path;
        m_revision = a->revision;
        m_edges.clear();
        std::string error;
        const std::vector<u8> file = readFile(ctx.assets->absolutePath(a->path)).value_or(std::vector<u8>());
        if (const auto map = scene::openNavMesh(file, &error)) m_edges = map->edges();
        else log::warn("{}: {}", a->path, error);
    }
    const math::vec4 wall = linear(colors().gizmoWalk, 1.0f), inside = linear(colors().gizmoWalk, 0.35f);
    const math::vec3 lift{0, 0.04f, 0}; // off the ground it lies on
    for (const scene::NavMap::Edge& e : m_edges) world.lines.push_back({.a = e.a + lift, .b = e.b + lift, .color = e.wall ? wall : inside, .width = e.wall ? 2.5f : 1.0f});
}

} // namespace ayana::editor
