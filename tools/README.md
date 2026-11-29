# tools

Python scripts used at build time or to regenerate sample content. They use only the Python standard library
(Python 3.9+).

| Script | When it runs | What it does |
|---|---|---|
| `reflect/ayana_reflect.py` | Every build, through `ayana_reflect()` (cmake/Reflection.cmake), when an annotated header changes | Reads `AYANA_COMPONENT` / `AYANA_STRUCT` / `AYANA_ENUM` / `AYANA_FIELD` annotations and writes the C++ code that registers those types with `ayana::reflect::Registry` (D-032) |
| `reflect/test_ayana_reflect.py` | `ctest` (`reflect_generator`) | Tests for the generator's parser and error messages |
| `reflect/ayana_manifest.py` | Every build (the `ayana_manifest` target) | Merges each module's JSON part (from `ayana_reflect.py --out-json`: types, fields, enums, `AYANA_FUNCTION`s, attributes, doc comments) into `build/<preset>/ayana-manifest.json`, resolving every type to a kind; fails on types the bindings can't represent (D-053) |
| `reflect/test_ayana_manifest.py` | `ctest` (`manifest`) | Tests for the merger, and checks of the built manifest |
| `gen_sample_art.py`, `gen_sample_audio.py`, `gen_sample_models.py` | By hand, rarely | Regenerate the Sandbox sample's textures, sounds and models |
| `linux/build-and-test.sh` | By hand | Reproduces the Linux CI job in Docker (D-030) |
