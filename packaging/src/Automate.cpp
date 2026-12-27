// Building games without anybody there (D-384): the packaged game played once, and the workflow that does it all on GitHub's computers.
#include "ayana/packaging/Package.h"

#include <ayana/assets/Project.h>
#include <ayana/scripting/NativeModule.h>

#include <format>
#include <fstream>
#include <random>

namespace ayana::packaging {

namespace fs = std::filesystem;

namespace {
std::string quoted(const fs::path& p) { // for the shell
#if defined(_WIN32)
    return "\"" + p.string() + "\"";
#else
    std::string out = "'";
    for (const char c : p.string()) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
#endif
}

// @PROJECT@: where the project is in its repository.
constexpr const char* kWorkflow = R"yml(# Builds the game for macOS, Windows and Linux. Written once by "ayana-build --setup-ci github"; it's yours to change.
#
# It runs when you push a tag such as v1.2, which becomes the game's version, or from the Actions tab with "Run workflow".
# Each system's .zip is under Artifacts on the run's page. The first run also builds Ayana, which takes a while; the next ones reuse it.
name: Build game

on:
  workflow_dispatch:
  push:
    tags: ["v*"]

permissions:
  contents: read

env:
  PROJECT: "@PROJECT@"
  AYANA_REPOSITORY: imariom/ayana
  AYANA_VERSION: main # a tag or a commit of Ayana: name one, so that a new Ayana doesn't change your builds

jobs:
  build:
    name: ${{ matrix.system }}
    runs-on: ${{ matrix.runner }}
    strategy:
      fail-fast: false
      matrix:
        include:
          - { system: macOS, runner: macos-latest, preset: macos-release }
          - { system: Windows, runner: windows-latest, preset: windows-release }
          - { system: Linux, runner: ubuntu-24.04, preset: linux-release }
    defaults:
      run:
        shell: bash
    steps:
      - uses: actions/checkout@v7.0.1
        with:
          path: game
          lfs: true
      - uses: actions/checkout@v7.0.1
        with:
          repository: ${{ env.AYANA_REPOSITORY }}
          ref: ${{ env.AYANA_VERSION }}
          path: ayana
      - id: ayana
        run: echo "commit=$(git -C ayana rev-parse HEAD)" >> "$GITHUB_OUTPUT"
      - uses: actions/cache@v6.1.0
        id: built
        with:
          path: ayana-installed
          key: ayana-${{ matrix.preset }}-${{ steps.ayana.outputs.commit }}
      - uses: actions/setup-dotnet@v6.1.0
        with:
          global-json-file: ayana/global.json
      - if: runner.os == 'Windows'
        uses: ilammy/msvc-dev-cmd@v1.13.0
      - if: runner.os == 'macOS'
        run: brew install ninja
      - if: runner.os == 'Linux'
        run: |
          sudo apt-get update
          sudo apt-get install -y --no-install-recommends clang lld ninja-build python3 \
            libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
            libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libdecor-0-dev \
            libasound2-dev libpulse-dev libudev-dev libdbus-1-dev libibus-1.0-dev zlib1g-dev libcurl4-openssl-dev
      - name: Build Ayana
        if: steps.built.outputs.cache-hit != 'true'
        working-directory: ayana
        run: |
          cmake --preset ${{ matrix.preset }} -DAYANA_BUILD_TESTS=OFF
          cmake --build --preset ${{ matrix.preset }}
          cmake --install build/${{ matrix.preset }} --component ayana --prefix ../ayana-installed
      - name: Build the game, and play it for 10 seconds
        run: |
          version=()
          if [ "$GITHUB_REF_TYPE" = tag ]; then version=(--version "${GITHUB_REF_NAME#v}"); fi
          ayana-installed/bin/ayana-build "game/$PROJECT" --output built --zip --check 10 --report built/report.json "${version[@]}"
      - uses: actions/upload-artifact@v7.0.2
        if: success()
        with:
          name: ${{ matrix.system }}
          path: |
            built/*.zip
            built/report.json
          if-no-files-found: error
)yml";
} // namespace

bool checkGame(const fs::path& game, double seconds, std::string& said) {
#if defined(__APPLE__)
    const fs::path program = game / "Contents" / "MacOS" / programName(game.stem().string());
#else
    const fs::path program = programOf(game);
#endif
    std::error_code ec;
    const fs::path scratch = fs::temp_directory_path(ec) / std::format("ayana-check-{:08x}", std::random_device{}()); // never the player's own saves
    fs::create_directories(scratch, ec);
    const int status = scripting::runProcess(std::format("{} --headless --max-seconds {} --save-dir {} --crash-dir {}", quoted(program), seconds, quoted(scratch / "save"), quoted(scratch / "crashes")), said);
    fs::remove_all(scratch, ec);
    return status == 0;
}

fs::path setUpGithub(const fs::path& project, std::string& error) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(project, ec);
    if (!fs::is_regular_file(root / "project.ayana", ec)) {
        error = "no project at " + project.string();
        return {};
    }
    fs::path repository = root;
    while (!fs::exists(repository / ".git", ec)) {
        if (repository == repository.parent_path()) {
            error = root.string() + " isn't in a Git repository: run git init in it first";
            return {};
        }
        repository = repository.parent_path();
    }
    const fs::path file = repository / ".github" / "workflows" / "build-game.yml";
    if (fs::exists(file, ec)) {
        error = file.string() + " is already there: it may have changes of yours. Move it away to write a new one";
        return {};
    }
    std::string at;
    for (const char c : fs::relative(root, repository, ec).generic_string()) at += c == '"' || c == '\\' ? std::string("\\") + c : std::string(1, c);
    std::string text = kWorkflow;
    text.replace(text.find("@PROJECT@"), 9, at);
    fs::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary);
    f << text;
    if (!f.flush()) {
        error = "can't write " + file.string();
        return {};
    }
    return file;
}

} // namespace ayana::packaging
