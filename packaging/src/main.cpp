// ayana-build: packages a project as a standalone game (D-207), for scripts and CI. The editor's File > Build Game
// does the same.
#include <ayana/packaging/Package.h>

#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
    ayana::packaging::Options options;
    bool bad = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--output" && i + 1 < argc) options.output = argv[++i];
        else if (a == "--player" && i + 1 < argc) options.player = argv[++i];
        else if (!a.starts_with("-") && options.project.empty()) options.project = argv[i];
        else bad = true;
    }
    if (bad || options.project.empty()) {
        std::fprintf(stderr, "ayana-build PROJECT [--output FOLDER] [--player FILE]\n\n"
                             "Makes a game for this system that runs without Ayana.\n"
                             "  --output   where it goes; PROJECT/Builds/<system> by default\n"
                             "  --player   the ayana-player to ship; the one next to ayana-build by default\n");
        return 2;
    }
    options.progress = [](const std::string& step) { std::printf("%s...\n", step.c_str()), std::fflush(stdout); };
    const ayana::packaging::Result r = ayana::packaging::packageGame(options);
    if (!r.ok) {
        std::fprintf(stderr, "ayana-build: %s\n", r.error.c_str());
        return 1;
    }
    std::printf("%s (%.1f MB, %zu assets, %.1f s)\n", r.game.string().c_str(), static_cast<double>(r.bytes) / 1e6, r.assets,
                r.seconds);
    return 0;
}
