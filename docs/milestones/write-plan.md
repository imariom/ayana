# Milestone 8, writing games in Ayana: plan

> **Status:** approved by the owner on 2026-12-30, and changed that day: **Lua, C# and C++ get the same priority.** The tasks, with what counts as done, are 8.1 to 8.8 in
> [TODO.md](../../TODO.md).

**Goal:** a script is made, written and mended without leaving Ayana, in any of the three languages, or built from nodes without writing at all.

## Order

| Step | Task | Size | What it needs that isn't here |
|---|---|---|---|
| 1 | 8.1 The Code panel | L | A text editor of our own |
| 2 | 8.2 Help while writing, in Lua, C# and C++ | XL | Luau.Analysis in the editor; the C# compiler that's in the .NET SDK; clangd, when it's installed |
| 2b | 8.9 The Code panel's bar, find box and map (the owner's list of 2026-12-30) | M | 8.2 |
| 3 | 8.3 Connected to the rest of the editor | M | 8.1 |
| 4 | 8.4 Assist in the code | M | 8.1 |
| 5 | 8.5 Flow: graphs that run | XL | Nothing: the manifest and the node canvas are there |
| 6 | 8.6 The Flow panel | L | 8.5, and 8.1 to show the code |
| 7 | 8.7 Watching a graph run | L | 8.6 |
| 8 | 8.8 Nodes of one's own, and Assist | L | 8.6 |

## The code editor (8.1 to 8.4)

* **Light, and it knows the engine** (D-047). No refactoring over a whole project, no debugger for C# or C++: those stay with an outside editor, which can still be chosen.
* **8.2 is one task on purpose.** Completion, help over a name, a call's parameters, underlined mistakes and going to where something is defined are done when all three languages have them.
  * **Lua:** Luau.Analysis, which `ayana-luau-check` uses already, with the generated `ayana.d.luau`.
  * **C#:** the compiler library in the .NET SDK. A C# project needs that SDK anyway, so nothing is added to Ayana.
  * **C++:** `clangd`, when it's installed; it comes with Xcode's tools and with LLVM. Without it: the engine's own functions and types from the module's headers, and the compiler's errors after a build.
* **A file in the editor has its own undo.** Saving is one step in the editor's history, like every other change to a file.

## Flow (8.5 to 8.8)

* **A graph belongs to no language.** It's turned into a plain list of what is done, and Lua, C# or C++ is written from that (D-419). Lua is what a new graph starts with, because it runs at once.
* **The same graph does the same in all three,** and a test plays each case in all three, as `tests/gameplay` does for scripts.
* **What's written can be read, and is shown** beside the graph. A graph can be turned into a script; a script doesn't become a graph.
* **Not in it:** stopping at a line of a script written by hand. What 8.7 builds would carry it.

## The sample

One small game made only with Flow, at the end (approved with the plan).

## Rules for the whole milestone

Those of [Milestone 5](look-plan.md#rules-for-the-whole-milestone), [6](tools-plan.md#rules-for-the-whole-milestone) and [7](extend-plan.md#rules-for-the-whole-milestone) hold. And:

* **Lua, C# and C++ alike.** A task isn't done with one of them. What a language can't have is said, with the reason.
* **No new library.** If one turns out to be needed, the owner is asked first.
