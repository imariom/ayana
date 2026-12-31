"""Writes THIRD_PARTY_NOTICES.md: what Ayana is made with, and the full license texts that have to go with it (D-373).

    python3 tools/licenses/make_notices.py             # after configuring: reads the libraries' own files in .cache/cpm
    python3 tools/licenses/make_notices.py --check     # a test: every library in cmake/Dependencies.cmake is listed, as pinned

When a library is added or updated, change LIBRARIES here and run it. The texts are the libraries' own, not typed in.
"""

import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CACHE = os.path.join(ROOT, ".cache", "cpm")
OUT = os.path.join(ROOT, "THIRD_PARTY_NOTICES.md")

GAMES = "Editor and games"
EDITOR = "Editor"
NEVER = "Not shipped"

ZLIB_IN_SDL = """Parts of SDL by others, under the zlib license above:

Copyright (C) 2001-2011 Andreas Schiffler
Copyright (C) 1998-2021 Gareth McCaughan
Copyright (C) 2020 Collabora Ltd.
Copyright (C) 2020-2021 Valve Corporation
Copyright (C) 2021 NVIDIA Corporation
Copyright (C) 2023 Max Maisel
Copyright (C) 2024 Wim Taymans
Copyright (C) 2025 Katharine Chui, Simon Wood, Michal Malý, Bernat Arlandis
Copyright (C) 2025 Mitchell Cairns
Copyright (C) 2025 Zuiki Inc."""

JSON_PARTS = """Parts of it by others:

Copyright (c) 2008-2009 Bjoern Hoehrmann (MIT License, as above)
Copyright (c) 2009 Florian Loitsch (MIT License, as above)
Copyright (c) 2018 The Abseil Authors (Apache License 2.0, see "Apache License 2.0" below)
2016-2021 Evan Nemerson (public domain, CC0 1.0)"""

PROGGY = """ProggyClean.ttf: Copyright (c) 2004, 2005 Tristan Grimmer (MIT License, as above)
ProggyForever.ttf: Disco Hello and Tristan Grimmer (MIT License, as above)"""

KHRONOS = """Copyright 2015-2026 The Khronos Group Inc.

Licensed under the Apache License, Version 2.0: see "Apache License 2.0" below."""

APPLE = """Copyright 2020-2025 Apple Inc.

Licensed under the Apache License, Version 2.0: see "Apache License 2.0" below."""

SLANG = """Its license texts and those of the libraries inside it are installed with the editor, in share/ayana/slang
(LICENSE, LICENSES and third-party-notices). The license itself is the Apache License 2.0, below, with the LLVM exception."""

DXC = """Only in the editor for Windows (dxcompiler.dll and dxil.dll). Microsoft's notes for the release put both under the LLVM license
that comes first here. The release also has Microsoft's own terms, which follow, and the compiler's source has the notices at the end."""

DONNA = """Only on Windows. Public domain, by Andrew M. (floodyberry): curve25519-donna ("Public Domain, or MIT") and ed25519-donna
("fully public-domain"). Valve's additions to them are under the license of GameNetworkingSockets."""

DOTNET = """The notices of the code inside .NET are in licenses/dotnet-third-party-notices.txt, which goes with the editor and with
each game that has C# scripts."""


class Lib:
    """`cpm`: its NAME in Dependencies.cmake, where `version` stands too. `texts`: files (in the cache folder of
    `folder`, or in the source tree with "/" in front), (file, pattern) for a part of a file, or text as it is."""

    def __init__(self, name, url, version, license, use, ships, texts=(), cpm=None, folder=None):
        self.name, self.url, self.version, self.license, self.use, self.ships = name, url, version, license, use, ships
        self.texts, self.cpm, self.folder = texts, cpm, folder or (cpm or "").lower()


class Text(str):
    pass


COMMENT = r"/\*(?:(?!\*/).)*?%s.*?\*/"

LIBRARIES = [
    Lib("SDL3", "https://github.com/libsdl-org/SDL", "release-3.4.20", "zlib", "Windows, input and gamepads", GAMES,
        ["LICENSE.txt", Text(ZLIB_IN_SDL)], cpm="SDL3"),
    Lib("HIDAPI (inside SDL)", "https://github.com/libusb/hidapi", "as in SDL", "BSD-3-Clause, chosen from the three it offers",
        "Gamepads", GAMES, ["src/hidapi/LICENSE-bsd.txt"], folder="sdl3"),
    Lib("yuv2rgb (inside SDL)", "https://github.com/descampsa/yuv2rgb", "as in SDL", "BSD-3-Clause", "Picture formats", GAMES,
        ["src/video/yuv2rgb/LICENSE"], folder="sdl3"),
    Lib("Sun libm (inside SDL)", "https://www.netlib.org/fdlibm/", "as in SDL", "Its own, permissive", "Math functions", GAMES,
        [("src/libm/e_pow.c", COMMENT % "Sun Microsystems")], folder="sdl3"),
    Lib("X.Org and Red Hat code (inside SDL)", "https://github.com/libsdl-org/SDL", "as in SDL", "MIT and similar",
        "Keyboards and displays, mostly on Linux", GAMES,
        [("src/events/imKStoUCS.c", COMMENT % "Jamey Sharp"), ("src/video/x11/xsettings-client.c", COMMENT % "Red Hat"),
         ("src/video/x11/edid-parse.c", COMMENT % "Red Hat")], folder="sdl3"),
    Lib("Box2D", "https://github.com/erincatto/box2d", "v3.2.0", "MIT", "2D physics", GAMES, ["LICENSE"], cpm="box2d"),
    Lib("Jolt Physics", "https://github.com/jrouwe/JoltPhysics", "v5.7.0", "MIT", "3D physics", GAMES, ["LICENSE"], cpm="JoltPhysics"),
    Lib("Recast Navigation", "https://github.com/recastnavigation/recastnavigation", "v1.6.0", "zlib", "Finding the way in 3D", GAMES,
        ["License.txt"], cpm="recastnavigation"),
    Lib("GameNetworkingSockets", "https://github.com/ValveSoftware/GameNetworkingSockets", "v1.6.1", "BSD-3-Clause",
        "Multiplayer's connections, changed by cmake/patches (D-398)", GAMES, ["LICENSE"], cpm="gamenetworkingsockets"),
    Lib("curve25519-donna and ed25519-donna (inside GameNetworkingSockets)", "https://github.com/floodyberry", "as in GameNetworkingSockets",
        "Public domain", "Encryption, on Windows", GAMES, [Text(DONNA)]),
    Lib("OpenSSL", "https://github.com/openssl/openssl", "4.1.1", "Apache-2.0", "Encryption, on macOS and Linux (its libcrypto)", GAMES,
        ["LICENSE.txt"], cpm="openssl"),
    Lib("Protocol Buffers", "https://github.com/protocolbuffers/protobuf", "v37.1", "BSD-3-Clause", "GameNetworkingSockets' messages", GAMES,
        ["LICENSE"], cpm="protobuf"),
    Lib("utf8_range (inside Protocol Buffers)", "https://github.com/protocolbuffers/utf8_range", "as in Protocol Buffers", "MIT",
        "Checking text", GAMES, ["third_party/utf8_range/LICENSE"], folder="protobuf"),
    Lib("Abseil", "https://github.com/abseil/abseil-cpp", "20260817.0", "Apache-2.0", "What Protocol Buffers is built on", GAMES,
        ["LICENSE"], cpm="abseil"),
    Lib("Luau", "https://github.com/luau-lang/luau", "0.748", "MIT", "Lua scripts", GAMES, ["LICENSE.txt"], cpm="luau"),
    Lib("Lua (inside Luau)", "https://www.lua.org", "as in Luau", "MIT", "Lua scripts", GAMES, ["lua_LICENSE.txt"], folder="luau"),
    Lib(".NET", "https://github.com/dotnet/runtime", "SDK 11.0.100 or later (global.json)", "MIT",
        "C# scripts: hosted by the editor, and compiled into games that have them", GAMES,
        ["/licenses/dotnet-LICENSE.txt", Text(DOTNET)]),
    Lib("miniaudio", "https://github.com/mackron/miniaudio", "0.11.26", "MIT No Attribution, or public domain", "Sound", GAMES,
        ["LICENSE"], cpm="miniaudio"),
    Lib("stb", "https://github.com/nothings/stb", "6b5799b", "MIT, or public domain", "Reading and writing pictures", GAMES,
        ["LICENSE"], cpm="stb"),
    Lib("HarfBuzz", "https://github.com/harfbuzz/harfbuzz", "15.2.0", "MIT (old style)", "Text in every script: which glyphs, and where", GAMES,
        ["COPYING"], cpm="harfbuzz"),
    Lib("SheenBidi", "https://github.com/Tehreer/SheenBidi", "v3.1.0", "Apache-2.0", "Text from right to left", GAMES, ["NOTICE"], cpm="sheenbidi"),
    Lib("cgltf", "https://github.com/jkuhlmann/cgltf", "v1.15", "MIT", "3D models", GAMES, ["LICENSE"], cpm="cgltf"),
    Lib("MikkTSpace", "https://github.com/mmikk/MikkTSpace", "3e895b4", "zlib", "Tangents of 3D models", GAMES,
        [("mikktspace.h", COMMENT % "Mikkelsen")], cpm="mikktspace"),
    Lib("bc7enc_rdo", "https://github.com/richgel999/bc7enc_rdo", "b943862", "MIT, or public domain", "Compressing textures", GAMES,
        ["LICENSE"], cpm="bc7enc"),
    Lib("meshoptimizer", "https://github.com/zeux/meshoptimizer", "v1.3", "MIT", "Simpler and virtualized models", GAMES,
        ["LICENSE.md"], cpm="meshoptimizer"),
    Lib("metal-cpp", "https://developer.apple.com/metal/cpp/", "metal-cpp_26", "Apache-2.0", "Metal, on macOS", GAMES,
        [Text(APPLE)], cpm="metal_cpp"),
    Lib("Vulkan-Headers", "https://github.com/KhronosGroup/Vulkan-Headers", "vulkan-sdk-1.4.363.0", "Apache-2.0 or MIT", "Vulkan", GAMES,
        [Text(KHRONOS)], cpm="VulkanHeaders"),
    Lib("volk", "https://github.com/zeux/volk", "vulkan-sdk-1.4.363.0", "MIT", "Loading Vulkan", GAMES, ["LICENSE.md"], cpm="volk"),
    Lib("Vulkan Memory Allocator", "https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator", "v3.5.0", "MIT",
        "Vulkan's memory", GAMES, ["LICENSE.txt"], cpm="VulkanMemoryAllocator"),
    Lib("D3D12 Memory Allocator", "https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator", "v3.3.1", "MIT",
        "Direct3D 12's memory, on Windows", GAMES, ["/licenses/D3D12MemoryAllocator-LICENSE.txt"], cpm="D3D12MemoryAllocator"),
    Lib("Inter", "https://github.com/rsms/inter", "v4.1", "SIL OFL 1.1", "The editor's font, and the default font of games", GAMES,
        ["/editor/assets/fonts/Inter-OFL.txt"]),
    Lib("Dear ImGui", "https://github.com/ocornut/imgui", "v1.93.1-docking", "MIT",
        "The editor's interface, changed by cmake/patches (D-016)", EDITOR, ["LICENSE.txt", Text(PROGGY)], cpm="imgui"),
    Lib("JSON for Modern C++", "https://github.com/nlohmann/json", "v3.12.0", "MIT", "Reading and writing JSON", EDITOR,
        ["LICENSE.MIT", Text(JSON_PARTS)], cpm="nlohmann_json"),
    Lib("Slang", "https://github.com/shader-slang/slang", "2026.23", "Apache-2.0 with the LLVM exception",
        "Compiling shaders (D-354)", EDITOR, [Text(SLANG)], cpm="slang_bin"),
    Lib("DirectX Shader Compiler", "https://github.com/microsoft/DirectXShaderCompiler", "v1.10.2611", "NCSA; Microsoft's terms come with it",
        "Compiling shaders for Direct3D 12, on Windows (D-387)", EDITOR,
        [Text(DXC), "/licenses/dxc-LICENSE-LLVM.txt", "/licenses/dxc-LICENSE-MS.txt", "/licenses/dxc-ThirdPartyNotices.txt"], cpm="dxc_bin"),
    Lib("JetBrains Mono", "https://github.com/JetBrains/JetBrainsMono", "v2.304", "SIL OFL 1.1", "Font for code", EDITOR,
        ["/editor/assets/fonts/JetBrainsMono-OFL.txt"]),
    Lib("Space Grotesk", "https://github.com/floriankarsten/space-grotesk", "2.0.0", "SIL OFL 1.1", "Font for headings", EDITOR,
        ["/editor/assets/fonts/SpaceGrotesk-OFL.txt"]),
    Lib("Lucide", "https://github.com/lucide-icons/lucide", "1.82.0", "ISC, parts MIT", "Icons", EDITOR,
        ["/editor/assets/fonts/lucide-LICENSE.txt"]),
    Lib("Gruvbox Material", "https://github.com/sainnhe/gruvbox-material-vscode", "6.5.2", "MIT", "Colors of two code themes (D-433)", EDITOR,
        ["/licenses/gruvbox-material-LICENSE.txt"]),
    Lib("CPM.cmake", "https://github.com/cpm-cmake/CPM.cmake", "v0.43.2", "MIT", "Fetching libraries (cmake/CPM.cmake)", NEVER),
    Lib("protoc", "https://github.com/protocolbuffers/protobuf", "37.1", "BSD-3-Clause", "Writing the code of GameNetworkingSockets' messages",
        NEVER, cpm="protoc_bin"),
    Lib("doctest", "https://github.com/doctest/doctest", "v2.5.3", "MIT", "Tests", NEVER, cpm="doctest"),
    Lib("Tracy", "https://github.com/wolfpld/tracy", "v0.15.0", "BSD-3-Clause", "Profiling, only with AYANA_ENABLE_TRACY", NEVER, cpm="tracy"),
]

HEAD = """# Third-party notices

What Ayana is made with, and the licenses that go with it. This file ships with the editor and with every game made with it: the
licenses ask for that. It's about others' work only; Ayana's own license is in LICENSE.

**Made by a script.** `tools/licenses/make_notices.py` writes it from the libraries' own files; change it there. `cmake/Dependencies.cmake`
has the exact versions.

| Component | Version | License | Used for | Ships with |
|---|---|---|---|---|
"""

NOTES = """
Used but not included: the system's libcurl on Linux; for development, MoltenVK, the Vulkan loader and Mesa. Font licenses are accepted
for fonts only (D-003).

"""


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def pins():
    """Each library in Dependencies.cmake, and what its CPMAddPackage() says."""
    text = read(os.path.join(ROOT, "cmake", "Dependencies.cmake"))
    slang = re.search(r"AYANA_SLANG_VERSION (\S+)\)", text).group(1)
    return {m.group(1): m.group(0).replace("${AYANA_SLANG_VERSION}", slang)
            for m in re.finditer(r"^\s+NAME\s+(\S+).*?\)$", text, re.M | re.S)}


def pinned(version, entry):
    if re.fullmatch(r"[0-9a-f]{7}", version):  # the start of a commit
        return "GIT_TAG " + version in entry
    return re.search(r"(?<![\d.])v?%s(?![\d.]*\d)" % re.escape(version.lstrip("v")), entry)


def problems():
    names = pins()
    found = ["%s is in Dependencies.cmake but not in LIBRARIES" % n for n in names if n not in {lib.cpm for lib in LIBRARIES}]
    for lib in LIBRARIES:
        if lib.cpm and lib.cpm not in names:
            found.append("%s isn't in Dependencies.cmake anymore" % lib.name)
        elif lib.cpm and not pinned(lib.version, names[lib.cpm]):
            found.append("%s is pinned to another version than %s" % (lib.name, lib.version))
    return found


def cached(folder, file):
    hits = [p for p in sorted(glob.glob(os.path.join(CACHE, folder, "*", file))) if os.path.isfile(p)]
    if not hits:
        sys.exit("no %s of %s in .cache/cpm: configure the project first" % (file, folder))
    return read(hits[-1])


def tidy(comment):
    lines = [re.sub(r"^ ?\*+ ?", "", line.rstrip()) for line in re.sub(r"^/\*+|\*+/$", "", comment.strip()).splitlines()]
    return "\n".join(line for line in lines if not re.fullmatch(r"=+", line.strip()))


def text_of(lib, item):
    if isinstance(item, Text):
        return item
    if isinstance(item, tuple):
        found = re.search(item[1], cached(lib.folder, item[0]), re.S)
        if not found:
            sys.exit("the notice in %s of %s isn't where it was" % (item[0], lib.name))
        return tidy(found.group(0))
    return read(os.path.join(ROOT, item[1:])) if item.startswith("/") else cached(lib.folder, item)


def make():
    out = [HEAD]
    for lib in LIBRARIES:
        out.append("| [%s](%s) | %s | %s | %s | %s |\n" % (lib.name, lib.url, lib.version, lib.license, lib.use, lib.ships))
    out.append(NOTES)
    sections = [(lib.name, "\n\n".join(text_of(lib, t).replace("\r", "").strip("\n") for t in lib.texts)) for lib in LIBRARIES if lib.ships != NEVER]
    sections.append(("Apache License 2.0", cached("metal_cpp", "LICENSE.txt").replace("\r", "").strip("\n")))
    for name, text in sections:
        out.append("## %s\n\n```text\n%s\n```\n\n" % (name, "\n".join(line.rstrip() for line in text.splitlines())))
    return "".join(out).rstrip("\n") + "\n"


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--check", action="store_true")
    check = args.parse_args().check
    found = problems()
    if check:
        text = read(OUT)
        for lib in LIBRARIES:
            row = "| [%s](%s) | %s |" % (lib.name, lib.url, lib.version)
            if row not in text or (lib.ships != NEVER and "\n## %s\n" % lib.name not in text):
                found.append("%s isn't in THIRD_PARTY_NOTICES.md as it is here" % lib.name)
    for problem in found:
        print(problem)
    if found:
        sys.exit("Change LIBRARIES in tools/licenses/make_notices.py, then run it.")
    if not check:
        with open(OUT, "w", encoding="utf-8", newline="\n") as f:
            f.write(make())


if __name__ == "__main__":
    main()
