#pragma once

// Navigation Meshes in the editor (TODO 3.9, D-264): building one from the level, and showing it in the Scene view.

#include <ayana/render/RenderWorld.h>
#include <ayana/scene/Navigation.h>

#include <string>
#include <vector>

namespace ayana::editor {

struct EditorContext;

// Makes the mesh of the object's Navigation Mesh from the scene's colliders, and keeps it in its file, or a new one beside the scene. One undo
// step. What's wrong, or "".
std::string buildNavigation(EditorContext& ctx, scene::EntityId id);

// Draws the meshes of the selected objects.
class NavigationView {
public:
    void addTo(render::RenderWorld& world, const EditorContext& ctx);
    const std::vector<scene::NavMap::Edge>& edges() const { return m_edges; }

private:
    std::string m_path; // what m_edges are from
    u64 m_revision = 0;
    std::vector<scene::NavMap::Edge> m_edges;
};

} // namespace ayana::editor
