#pragma once

#include <ayana/core/Types.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ayana::platform {
class Platform;
class Program;
} // namespace ayana::platform

namespace ayana::editor {

// The other players of a Play with several (D-402): each is an ayana-player with a window of its own, which joins the editor's game.
class OtherPlayers {
public:
    OtherPlayers();
    ~OtherPlayers();
    struct Start {
        int count = 0;
        std::filesystem::path project;
        std::string scene;               // an asset path
        std::filesystem::path sceneFrom; // the scene with its unsaved changes; empty: as it's saved
        u16 port = 0;
        std::string password;
        bool inBackground = false; // for checks: the windows leave the keyboard alone, and there's no sound
    };
    bool start(platform::Platform& platform, const Start& start); // false, and logged, if one can't
    void update();   // what they log goes to the Console, as "Player 2: ..."
    void stop();     // asks them to close, and closes who doesn't
    usize running() const;

private:
    struct Player {
        int number = 0;
        std::unique_ptr<platform::Program> program;
        std::string line;     // not whole yet
        bool playing = false; // its scripts run: before that it only says that it starts
        std::chrono::steady_clock::time_point asked{};
    };
    void read(Player& p);
    std::vector<Player> m_players, m_closing;
};

} // namespace ayana::editor
