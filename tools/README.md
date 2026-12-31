# tools

Python scripts used at build time or to regenerate sample content. They use only the Python standard library
(Python 3.9+).

| Script | When it runs | What it does |
|---|---|---|
| `reflect/ayana_reflect.py` | Every build, through `ayana_reflect()` (cmake/Reflection.cmake), when an annotated header changes | Reads `AYANA_COMPONENT` / `AYANA_STRUCT` / `AYANA_ENUM` / `AYANA_FIELD` annotations and writes the C++ code that registers those types with `ayana::reflect::Registry` (D-032) |
| `reflect/test_ayana_reflect.py` | `ctest` (`reflect_generator`) | Tests for the generator's parser and error messages |
| `reflect/ayana_manifest.py` | Every build (the `ayana_manifest` target) | Merges each module's JSON part (from `ayana_reflect.py --out-json`: types, fields, enums, `AYANA_FUNCTION`s, attributes, doc comments) into `build/<preset>/ayana-manifest.json`, resolving every type to a kind; fails on types the bindings can't represent (D-053) |
| `reflect/test_ayana_manifest.py` | `ctest` (`manifest`) | Tests for the merger, and checks of the built manifest |
| `bindgen/ayana_bindgen.py` | Every build (the `ayana_bindings` target), when the manifest changes | Generates the script bindings from the manifest: the C ABI (`ayana_api.h` + implementation), the Lua bindings, Luau type definitions (`ayana.d.luau`), C# wrappers, C++ module wrappers (D-054) |
| `flow/` (C++, `ayana-flow`) | `ctest` (`gameplay_flow_*`) | Writes the Lua, C# or C++ script of a Flow graph (D-426) |
| `luau-check/` (C++, `ayana-luau-check`) | `ctest` (`luau_definitions*`) | Type-checks Luau scripts against `ayana.d.luau` with Luau.Analysis |
| `lostgate-assets/build.py` | By hand, rarely | Regenerate the Lost Gate sample's models, sounds, pictures and scene (needs numpy, Pillow and the Polyland pack) |
| `emberwood-assets/build.py` | By hand, rarely | Regenerate the Emberwood sample's art, sounds, map and scene (needs Pillow) |
| `gen_sample_art.py`, `gen_sample_audio.py`, `gen_sample_models.py` | By hand, rarely | Regenerate the Sandbox sample's textures, sounds and models |
| `gen_platformer_cs.py` | By hand, after changing the Sandbox's scene or prefabs | Regenerates the "2D Platformer (C#)" overlay's scene and prefabs from the Sandbox's (each Lua script → the matching C# class; D-063) |
| `linux/build-and-test.sh` | By hand | Reproduces the Linux CI job in Docker (D-030) |
