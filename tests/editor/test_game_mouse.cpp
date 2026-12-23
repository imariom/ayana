#include "GameMouse.h"

#include <doctest/doctest.h>

using ayana::editor::GameMouse;

namespace {
GameMouse::Frame playing() {
    GameMouse::Frame f;
    f.playing = f.gameVisible = f.gameLocksCursor = true;
    return f;
}
} // namespace

TEST_CASE("GameMouse: Play gives a game that locks the cursor the mouse") {
    GameMouse m;
    m.play();
    CHECK(m.update(playing()));
    GameMouse::Frame free = playing();
    free.gameLocksCursor = false;
    CHECK_FALSE(m.update(free)); // a game that doesn't lock never captures it
    CHECK(m.update(playing()));
}

TEST_CASE("GameMouse: Escape frees the mouse, and a click on the Game view takes it again") {
    GameMouse m;
    m.play();
    m.update(playing());
    GameMouse::Frame esc = playing();
    esc.escape = true;
    CHECK_FALSE(m.update(esc));
    CHECK_FALSE(m.update(playing())); // stays free

    GameMouse::Frame elsewhere = playing();
    elsewhere.clicked = true;
    CHECK_FALSE(m.update(elsewhere)); // a click on another panel

    GameMouse::Frame onGame = playing();
    onGame.clicked = onGame.gameHovered = true;
    CHECK(m.update(onGame));
    GameMouse::Frame clickWhileCaptured = playing();
    clickWhileCaptured.clicked = true; // the held pointer may not read as over the view: the game keeps it
    CHECK(m.update(clickWhileCaptured));
}

TEST_CASE("GameMouse: Pause, another app, a hidden Game view and Stop give the mouse back") {
    GameMouse m;
    m.play();
    GameMouse::Frame paused = playing();
    paused.paused = true;
    CHECK_FALSE(m.update(paused));
    CHECK(m.update(playing())); // Resume: it still has focus

    GameMouse::Frame away = playing();
    away.editorFocused = false;
    CHECK_FALSE(m.update(away));
    CHECK_FALSE(m.update(playing())); // back in the editor: a click on the Game view is needed

    m.play();
    GameMouse::Frame hidden = playing();
    hidden.gameVisible = false;
    CHECK_FALSE(m.update(hidden));

    m.play();
    GameMouse::Frame stopped = playing();
    stopped.playing = false;
    CHECK_FALSE(m.update(stopped));
    CHECK_FALSE(m.focused);
}
