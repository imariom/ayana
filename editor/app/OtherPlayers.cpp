#include "OtherPlayers.h"

#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/platform/Platform.h>

#include <format>

namespace ayana::editor {

OtherPlayers::OtherPlayers() = default;

OtherPlayers::~OtherPlayers() {
    stop();
    for (Player& p : m_closing)
        if (p.program->running()) p.program->kill();
}

bool OtherPlayers::start(platform::Platform& platform, const Start& start) {
#if defined(_WIN32)
    const std::filesystem::path player = executableDir() / "ayana-player.exe";
#else
    const std::filesystem::path player = executableDir() / "ayana-player";
#endif
    std::error_code ec;
    if (!std::filesystem::exists(player, ec)) {
        log::error("Play with several players needs ayana-player next to the editor ({})", player.string());
        return false;
    }
    for (int i = 0; i < start.count; ++i) {
        const int number = i + 2;
        // Each saves on its own, and none where the editor's Play does.
        std::vector<std::string> args = {player.string(), "--project", start.project.string(), "--scene", start.scene, "--join",
                                         std::format("127.0.0.1:{}", start.port), "--password", start.password, "--name", std::format("Player {}", number),
                                         "--title", std::format("Player {}", number), "--row", std::to_string(start.count - 1 - i), "--ends-with-host", "--quiet",
                                         "--save-dir", (start.project / "Library" / "Players" / std::to_string(number)).string()};
        if (!start.sceneFrom.empty()) args.insert(args.end(), {"--scene-from", start.sceneFrom.string()});
        if (start.inBackground) args.push_back("--in-background");
        Player p;
        p.number = number;
        p.program = platform.startProgram(args);
        if (!p.program) {
            log::error("Player {} can't start ({})", number, player.string());
            return false;
        }
        m_players.push_back(std::move(p));
    }
    return true;
}

void OtherPlayers::read(Player& p) {
    p.line += p.program->output();
    for (usize end; (end = p.line.find('\n')) != std::string::npos; p.line.erase(0, end + 1)) {
        std::string_view text = std::string_view(p.line).substr(0, end);
        if (text.ends_with('\r')) text.remove_suffix(1);
        if (text.starts_with('[')) // "[12:30:01] INFO  ..."
            if (const usize time = text.find("] "); time != std::string_view::npos) text.remove_prefix(time + 2);
        const auto is = [&](std::string_view level) {
            if (!text.starts_with(level)) return false;
            text.remove_prefix(level.size());
            text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
            return true;
        };
        if (is("ERROR")) log::error("Player {}: {}", p.number, text);
        else if (is("WARN")) log::warn("Player {}: {}", p.number, text);
        else if (is("INFO") && p.playing) log::info("Player {}: {}", p.number, text);
        p.playing |= text.find("cripts started") != std::string_view::npos;
    }
}

void OtherPlayers::update() {
    std::erase_if(m_players, [this](Player& p) {
        read(p);
        if (p.program->running()) return false;
        read(p);
        log::info("Player {} closed", p.number);
        return true;
    });
    std::erase_if(m_closing, [](Player& p) {
        (void)p.program->output(); // so that it isn't held up by what nobody reads
        if (!p.program->running()) return true;
        if (std::chrono::steady_clock::now() - p.asked < std::chrono::seconds(3)) return false;
        p.program->kill();
        return true;
    });
}

void OtherPlayers::stop() {
    for (Player& p : m_players) {
        p.program->stop();
        p.asked = std::chrono::steady_clock::now();
        m_closing.push_back(std::move(p));
    }
    m_players.clear();
}

usize OtherPlayers::running() const { return m_players.size(); }

} // namespace ayana::editor
