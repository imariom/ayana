#pragma once

// Who has the mouse while a game plays in the editor (D-272). A game that locks the cursor
// (input.set_cursor_locked) gets it, hidden and held in place, once the Game view has focus: Play gives it focus,
// and so does a click on it. Escape, a click elsewhere, Pause and leaving the editor give the mouse back, as in
// Unity's Game view.

namespace ayana::editor {

struct GameMouse {
    struct Frame {
        bool playing = false;
        bool paused = false;          // paused, or waiting for a debugger
        bool gameVisible = false;     // the Game tab is shown
        bool gameHovered = false;     // the pointer is over the Game view
        bool clicked = false;         // a mouse button went down this frame
        bool escape = false;          // Escape went down this frame
        bool editorFocused = true;    // one of the editor's windows has the keyboard
        bool gameLocksCursor = false; // the game asked for a locked cursor
    };

    bool focused = false;  // the Game view has focus
    bool captured = false; // the game has the mouse now

    // Play starts with the Game view in front, as Unity does.
    void play() { focused = true, captured = false; }
    void stop() { focused = captured = false; }

    // Once a frame. Returns `captured`.
    bool update(const Frame& f) {
        if (!f.playing) {
            stop();
            return false;
        }
        // While captured the pointer is held over the Game view, so a click there keeps focus.
        if (f.clicked && !captured) focused = f.gameHovered;
        if (f.escape && captured) focused = false;
        if (!f.editorFocused || !f.gameVisible) focused = false;
        captured = focused && f.gameLocksCursor && !f.paused;
        return captured;
    }
};

} // namespace ayana::editor
