// --debug-procedural (TODO 4.21, D-296), on the Countryside sample: what its Scatters and its Road place is there when the
// scene opens, without a step to undo; a rule changed places things again in the same undo step, which undoes and redoes
// exactly; painting a Scatter's cells places things there, and undoes; moving a Road's point lays it again, and undoes.

#include "../EditorApp.h"

#include <ayana/scene/Procedural.h>

#include <format>

namespace ayana::editor {

namespace {
usize placedUnder(const scene::Scene& s, scene::EntityId owner) {
    usize n = 0;
    for (const scene::EntityId c : s.children(owner))
        if (s.has<scene::Generated>(c)) ++n;
    return n;
}
scene::EntityId named(const scene::Scene& s, std::string_view name) {
    for (const scene::EntityId e : s.all())
        if (s.name(e) == name) return e;
    return scene::kNoEntity;
}
} // namespace

void EditorApp::debugProcedural(u64 frame) {
    static scene::EntityId forest = scene::kNoEntity, road = scene::kNoEntity;
    static usize trees = 0, more = 0, roadPieces = 0;
    if (frame < 5) return;
    switch (frame) {
    case 5: {
        forest = named(m_scene, "Forest");
        road = named(m_scene, "Road");
        if (!check(forest != scene::kNoEntity && road != scene::kNoEntity, "procedural: the Countryside has its Forest and its Road")) return endCheck();
        trees = placedUnder(m_scene, forest);
        roadPieces = placedUnder(m_scene, road);
        check(trees > 20 && roadPieces > 40, std::format("procedural: placed on opening ({} in the forest, {} along the road)", trees, roadPieces));
        check(!scene::anyStale(m_scene), "procedural: all up to date");
        check(!m_commands.canUndo() && !m_commands.dirty(), "procedural: opening it is no edit");
        break;
    }
    case 6: // a rule changes, as the Inspector changes it: twice as many pines
        m_scene.get<scene::Scatter>(forest)->rules[0].density *= 2.0f;
        m_commands.markEdit("Change Scatter");
        break;
    case 8:
        more = placedUnder(m_scene, forest);
        check(more > trees, std::format("procedural: more placed with the rule changed ({} to {})", trees, more));
        check(m_commands.undoCount() == 1, std::format("procedural: one undo step ({})", m_commands.undoCount()));
        m_commands.undo();
        break;
    case 9:
        check(placedUnder(m_scene, forest) == trees, std::format("procedural: undo puts back what was placed ({})", placedUnder(m_scene, forest)));
        check(!scene::anyStale(m_scene), "procedural: and the rules with it");
        m_commands.redo();
        break;
    case 10:
        check(placedUnder(m_scene, forest) == more, "procedural: redo places them again");
        m_commands.undo();
        break;
    case 11: { // the Scatter brush: every cell painted
        scene::Scatter& sc = *m_scene.get<scene::Scatter>(forest);
        std::fill(sc.painted.begin(), sc.painted.end(), u8{1});
        m_commands.markEdit("Paint Scatter");
        break;
    }
    case 13: {
        const usize painted = placedUnder(m_scene, forest);
        check(painted > trees * 2, std::format("procedural: painting all of it places more ({} to {})", trees, painted));
        m_commands.undo();
        break;
    }
    case 14:
        check(placedUnder(m_scene, forest) == trees, "procedural: and painting undoes");
        // The road's last point moves further out: a longer road.
        m_scene.get<scene::Road>(road)->points.back().x += 10.0f;
        m_commands.markEdit("Change Road");
        break;
    case 16:
        check(placedUnder(m_scene, road) > roadPieces, std::format("procedural: a longer road ({} to {})", roadPieces, placedUnder(m_scene, road)));
        m_commands.undo();
        break;
    case 17:
        check(placedUnder(m_scene, road) == roadPieces, "procedural: and it undoes");
        check(!scene::anyStale(m_scene), "procedural: everything up to date at the end");
        endCheck();
        break;
    default: break;
    }
}

} // namespace ayana::editor
