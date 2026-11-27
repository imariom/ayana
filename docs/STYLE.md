# Code style

The UI style guide is `docs/design/STYLE.md`. This file is about code.

## Formatting

* `.clang-format` (LLVM-based, 4 spaces, 110 columns) is the source of truth. Run `clang-format -i` on changed files.
* Header guard: `#pragma once`.
* Include order: own header, project headers (`"..."`/`<ayana/...>`), third-party, standard library. Groups are
  separated by blank lines.

## Naming

| Kind | Style | Example |
|---|---|---|
| Namespaces | lower_case | `ayana::rhi` |
| Types, enums, enum values | PascalCase | `CommandList`, `LoadOp::Clear` |
| Functions, methods, variables | camelCase | `beginRenderPass`, `frameIndex` |
| Member variables | `m_` + camelCase | `m_device` |
| Constants | `k` + PascalCase | `kMaxFramesInFlight` |
| Macros | `AYANA_` + UPPER_CASE | `AYANA_ASSERT` |
| Files | PascalCase per main type | `JobSystem.cpp` |

## Rules

* C++20. No exceptions for control flow. Use `AYANA_VERIFY` for invariants that must hold in release, and
  `AYANA_ASSERT` for debug-only checks.
* No raw `new`/`delete` in engine code. Prefer `std::unique_ptr` and the RHI handle types.
* Module boundaries (docs/ARCHITECTURE.md) are enforced by CMake; don't add dependencies that point the wrong way.
* Zero warnings at the project warning level. Fix the warning rather than disabling it. Disabling a warning needs
  an entry in docs/DECISIONS.md.
* Editor UI: every color and size comes from `editor/app/Theme.h` tokens. Never hard-code a color in a panel.
* No console SDK names or NDA API identifiers anywhere in this repository.
* Tests: doctest, one `tests/test_<module>.cpp` per module, registered in `tests/CMakeLists.txt`.
* Commits: small, building and tested. Use an imperative subject line with a module prefix
  (`rhi: add buffer barriers`).
