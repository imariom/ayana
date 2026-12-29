// The UI Elements panel's eye and lock (D-128): editor only, undoable, and the game's active flags untouched.

#include "EditorCommands.h"
#include "EditorContext.h"
#include "UiKinds.h"

#include <ayana/scene/Ui.h>
#include <doctest/doctest.h>

using namespace ayana;
using namespace ayana::editor;

namespace {

struct Fixture {
    scene::Scene scene{"Test"};
    render::Camera camera;
    EditorContext ctx;
    EditorCommands commands{ctx};
    scene::EntityId canvas, menu, button;

    Fixture() {
        ctx.scene = &scene;
        ctx.camera = &camera;
        ctx.commands = &commands;
        canvas = scene.create("Canvas");
        scene.set<scene::UiCanvas>(canvas);
        scene.set<scene::UiRect>(canvas);
        menu = scene.create("Pause Menu", canvas);
        scene.set<scene::UiRect>(menu);
        scene.info(menu).active = false; // the game opens it later
        button = scene.create("Resume", menu);
        scene.set<scene::UiRect>(button);
        commands.endFrame(); // baseline
    }
};

} // namespace

TEST_CASE("the eye shows a hidden element in the designer only") {
    Fixture f;
    CHECK_FALSE(uiShownInDesigner(f.scene, f.button)); // its parent is hidden
    toggleUiShownInDesigner(f.ctx, f.menu);
    f.commands.endFrame();
    CHECK(uiShownInDesigner(f.scene, f.menu));
    CHECK(uiShownInDesigner(f.scene, f.button));
    CHECK_FALSE(f.scene.info(f.menu).active); // the game still starts with it hidden
    REQUIRE(f.commands.undoCount() == 1);
    CHECK(f.commands.undoName(0) == "Show in Designer");

    // While the designer lays out, it's active; afterwards the game's flag is back.
    {
        const UiDesignerView view(f.scene, true);
        CHECK(f.scene.info(f.menu).active);
        CHECK(f.scene.isActiveInHierarchy(f.button));
    }
    CHECK_FALSE(f.scene.info(f.menu).active);
    { // playing: the game as it is
        const UiDesignerView view(f.scene, false);
        CHECK_FALSE(f.scene.info(f.menu).active);
    }

    f.commands.undo();
    CHECK_FALSE(uiShownInDesigner(f.scene, f.menu));
    CHECK_FALSE(f.scene.has<scene::UiEditorFlags>(f.menu)); // nothing set: no component
}

TEST_CASE("the eye hides a shown element in the designer only") {
    Fixture f;
    toggleUiShownInDesigner(f.ctx, f.canvas);
    CHECK_FALSE(uiShownInDesigner(f.scene, f.canvas));
    {
        const UiDesignerView view(f.scene, true);
        CHECK_FALSE(f.scene.info(f.canvas).active);
    }
    CHECK(f.scene.info(f.canvas).active);
    toggleUiShownInDesigner(f.ctx, f.canvas); // and back
    CHECK(uiShownInDesigner(f.scene, f.canvas));
    CHECK_FALSE(f.scene.has<scene::UiEditorFlags>(f.canvas));
}

TEST_CASE("a change made while the designer's view is applied is kept") {
    Fixture f;
    toggleUiShownInDesigner(f.ctx, f.menu);
    {
        const UiDesignerView view(f.scene, true);
        f.scene.info(f.menu).active = false; // e.g. a previewed Close button hides it
    }
    CHECK_FALSE(f.scene.info(f.menu).active);
    toggleUiShownInDesigner(f.ctx, f.canvas); // hidden in the designer
    {
        const UiDesignerView view(f.scene, true);
        f.scene.info(f.canvas).active = true; // something shows it for real
    }
    CHECK(f.scene.info(f.canvas).active);
}

TEST_CASE("a lock covers the element and its children, and undoes") {
    Fixture f;
    toggleLocked(f.ctx, f.menu);
    f.commands.endFrame();
    CHECK(lockedSelf(f.scene, f.menu));
    CHECK(isLocked(f.scene, f.button));
    CHECK_FALSE(lockedSelf(f.scene, f.button));
    CHECK_FALSE(isLocked(f.scene, f.canvas));
    REQUIRE(f.commands.undoCount() == 1);
    CHECK(f.commands.undoName(0) == "Lock UI Element");
    f.commands.undo();
    CHECK_FALSE(isLocked(f.scene, f.button));
    f.commands.redo();
    CHECK(isLocked(f.scene, f.button));
}

TEST_CASE("the eye and the lock of the scene's objects (D-390)") {
    Fixture f;
    const scene::EntityId house = f.scene.create("House"), door = f.scene.create("Door", house), off = f.scene.create("Off");
    f.scene.info(off).active = false;
    f.commands.endFrame();
    const usize steps = f.commands.undoCount();
    setHiddenInScene(f.ctx, {house, off}, true);
    f.commands.endFrame();
    CHECK(f.commands.undoCount() == steps + 1);
    CHECK(hiddenInScene(f.scene, door)); // with its parent
    CHECK_FALSE(hiddenInSceneSelf(f.scene, door));
    CHECK_FALSE(drawnInScene(f.ctx, door));
    CHECK(f.scene.isActiveInHierarchy(door)); // the game shows it
    CHECK(hiddenObjects(f.scene).size() == 2);
    {
        const SceneEyeView view(f.scene, true);
        CHECK_FALSE(f.scene.isActiveInHierarchy(door));
    }
    CHECK(f.scene.info(house).active);
    CHECK_FALSE(f.scene.info(off).active); // off in the game stays off
    f.ctx.playing = true;
    CHECK(drawnInScene(f.ctx, door)); // playing: the game as it is
    f.ctx.playing = false;

    // A UI element's eye is the designer's: the Scene view doesn't follow it.
    toggleUiShownInDesigner(f.ctx, f.canvas);
    CHECK_FALSE(hiddenInScene(f.scene, f.canvas));

    setLocked(f.ctx, {door}, true);
    CHECK(isLocked(f.scene, door));
    CHECK_FALSE(isLocked(f.scene, house));
    f.commands.selectAll(); // not what's hidden or locked
    CHECK_FALSE(f.ctx.isSelected(door));
    CHECK_FALSE(f.ctx.isSelected(house));
    setHiddenInScene(f.ctx, hiddenObjects(f.scene), false);
    setLocked(f.ctx, lockedObjects(f.scene), false);
    CHECK_FALSE(f.scene.has<scene::UiEditorFlags>(house)); // nothing set: no component
    CHECK_FALSE(f.scene.has<scene::UiEditorFlags>(door));
}
