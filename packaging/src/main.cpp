// ayana-build: packages a project as a standalone game (D-207), for scripts and CI. The editor's File > Build Game
// does the same. It can also zip the game, play it once, and write a report and a CI workflow (D-384).
#include <ayana/packaging/Package.h>

#include <charconv>
#include <cstdio>
#include <format>
#include <fstream>
#include <string>
#include <string_view>

namespace fs = std::filesystem;
namespace packaging = ayana::packaging;

namespace {
std::string jsonText(std::string_view text) { // not "quoted": std::quoted would be taken instead
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += std::string("\\") + c;
        else if (static_cast<unsigned char>(c) < 32) out += std::format("\\u{:04x}", static_cast<int>(c));
        else out += c;
    }
    return out + "\"";
}
std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
} // namespace

int main(int argc, char** argv) {
    packaging::Options options;
    std::string ci, report;
    int check = 0; // seconds
    bool bad = false, zip = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--output" && more) options.output = argv[++i];
        else if (a == "--player" && more) options.player = argv[++i];
        else if (a == "--version" && more) options.version = argv[++i], bad |= options.version.empty();
        else if (a == "--zip") zip = true;
        else if (a == "--check" && more) {
            const std::string_view s = argv[++i];
            const auto [end, wrong] = std::from_chars(s.data(), s.data() + s.size(), check);
            bad |= wrong != std::errc() || end != s.data() + s.size() || check < 1 || check > 3600;
        } else if (a == "--report" && more) report = argv[++i];
        else if (a == "--setup-ci" && more) ci = argv[++i], bad |= ci != "github";
        else if (!a.starts_with("-") && options.project.empty()) options.project = argv[i];
        else bad = true;
    }
    if (bad || options.project.empty()) {
        std::fprintf(stderr, "ayana-build PROJECT [options]\n\n"
                             "Makes a game for this system that runs without Ayana.\n"
                             "  --output FOLDER     where it goes; PROJECT/Builds/<system> by default\n"
                             "  --version VERSION   the game's version; the project's by default\n"
                             "  --zip               also a .zip of it, to hand out\n"
                             "  --check SECONDS     then plays it that long without a window, and fails if there were errors\n"
                             "  --report FILE       what was made, as JSON\n"
                             "  --player FILE       the ayana-player to ship; the one next to ayana-build by default\n\n"
                             "ayana-build PROJECT --setup-ci github\n\n"
                             "Writes a workflow that builds the game for macOS, Windows and Linux on GitHub. Builds nothing now.\n");
        return 2;
    }
    std::string error;
    if (!ci.empty()) {
        const fs::path file = packaging::setUpGithub(options.project, error);
        if (file.empty()) return std::fprintf(stderr, "ayana-build: %s\n", error.c_str()), 1;
        std::printf("%s\nCommit it and push. Then push a tag such as v1.0, or start it from the repository's Actions tab.\n", file.string().c_str());
        return 0;
    }
    options.progress = [](const std::string& step) { std::printf("%s...\n", step.c_str()), std::fflush(stdout); };
    const packaging::Result r = packaging::packageGame(options);
    error = r.error;
    fs::path zipped;
    if (r.ok && check > 0) {
        options.progress(std::format("Playing it for {} seconds", check));
        if (std::string said; !packaging::checkGame(r.game, check, said)) error = "the game had errors when it was played:\n" + said;
    }
    if (r.ok && error.empty() && zip) {
        options.progress("Zipping it");
        zipped = r.game.parent_path() / std::format("{}-{}-{}.zip", r.name, r.version, packaging::hostSystem());
        if (!packaging::writeZip(r.game, zipped, error)) zipped.clear();
    }
    std::error_code ec;
    if (!report.empty()) {
        if (const fs::path folder = fs::path(report).parent_path(); !folder.empty()) fs::create_directories(folder, ec);
        std::ofstream f(report, std::ios::binary | std::ios::trunc);
        f << "{\n  \"ok\": " << (error.empty() ? "true" : "false") << ",\n  \"error\": " << jsonText(error) << ",\n  \"name\": " << jsonText(r.name) << ",\n  \"version\": " << jsonText(r.version)
          << ",\n  \"system\": " << jsonText(packaging::hostSystem()) << ",\n  \"game\": " << jsonText(utf8(r.game)) << ",\n  \"bytes\": " << r.bytes << ",\n  \"zip\": " << jsonText(utf8(zipped))
          << ",\n  \"zipBytes\": " << (zipped.empty() ? 0 : fs::file_size(zipped, ec)) << ",\n  \"assets\": " << r.assets << ",\n  \"checkedSeconds\": " << (r.ok ? check : 0)
          << ",\n  \"seconds\": " << std::format("{:.1f}", r.seconds) << "\n}\n";
        if (!f.flush() && error.empty()) error = "can't write " + report;
    }
    if (!error.empty()) return std::fprintf(stderr, "ayana-build: %s\n", error.c_str()), 1;
    std::printf("%s (%.1f MB, %zu assets, %.1f s)\n", r.game.string().c_str(), static_cast<double>(r.bytes) / 1e6, r.assets, r.seconds);
    if (!zipped.empty()) std::printf("%s (%.1f MB)\n", zipped.string().c_str(), static_cast<double>(fs::file_size(zipped, ec)) / 1e6);
    return 0;
}
