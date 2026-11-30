# Polish phase 2, scripting: findings and design

> **Status:** approved (all three questions: yes). Step 2.1 is done (D-092): S1 to S3, S6, S9 and S10 are fixed and
> tested. Step 2.2, the recovery copy, is done (D-093), and step 2.3, the lifecycle (D-094: S7 and S8 fixed). Step
> 2.4, the data for the Scripts list (D-095), and step 2.5, running it with one card per script (D-096), are done:
> an object can have several scripts. Step 2.6, scripts finding each other, is done (D-097), and so is 2.7, no
> garbage and the limits (D-098: S11 and S12 fixed). Step 2.8, the samples and docs, is done (D-099), and the
> owner tried it and reported that it works (2026-11-30): the scripting phase is done. The findings below describe `bfcb06f`, before the fixes.

## What breaking it showed (at `bfcb06f`, macOS, headless player)

Each case ran in a throwaway project with a time limit. The editor runs the same engine code in its own process,
so a crash or freeze there takes unsaved work with it. **Autosave is off by default.**

### Crashes and freezes

| # | What a user does | Result |
|---|---|---|
| S1 | An object with a collider has **scale 0**, a box of size 0, a negative circle radius, or a NaN position, and presses Play | **Crash** (Box2D assertion). Checked in the editor with scale 0: it exits |
| S2 | A script sets a position or velocity to NaN or infinity (an easy divide by zero) | Lua: **crash**. C#: **freeze** |
| S3 | A spawned object's script spawns another of itself | Lua: **crash** (segfault). C#: **freeze** |
| S4 | C#: an endless loop | **Freeze** (Lua stops it after 1 s with a clear error) |
| S5 | C#: endless recursion | **Crash**. .NET can't catch a stack overflow |
| S6 | C#: an exception in `async void` after an `await` | **Crash** |

### Scripts that silently don't run

| # | Case | Result |
|---|---|---|
| S7 | A scripted object starts **inactive** and is activated during Play | Its script **never runs** (Lua and C#). A very common game pattern |
| S8 | A script is added to an object during Play | It never runs; no message |

### Weak error reports and limits

| # | Case | Result |
|---|---|---|
| S9 | C#: an exception in a constructor or static constructor | Only a warning, "Exception has been thrown by the target of an invocation": no cause, file or line |
| S10 | C#: calling the engine from another thread (`Task.Run`) | Nothing stops it. It didn't fail in this run, but the engine isn't thread-safe |
| S11 | Each C# call that passes text (`Input.Down("space")`) | About 44 bytes of garbage per call (average over `Down` and `Axis`) |
| S12 | Memory growth, log spam, `game.restart()` in `on_start` | No memory limit (the C# test held 900 MB without complaint); 5,000 prints a frame produced 300,000 log entries; the restart loop repeats silently |

**Held up:** Lua endless loops, recursion and repeated errors (reported once, script paused); Lua syntax errors and
missing files; objects destroying themselves or each other, including in triggers; removing a script from inside
itself; a missing C# class (a warning). Not tested: C++ modules (a bad pointer is known to crash the editor) and hot
reload under stress.

### Also missing
At most one script per language on an object; no way to get another script; no fixed-step update; no
"destroyed", "enabled" or "disabled" callbacks.

## Design

### 1. Crashes first
* **Physics never receives invalid values** (S1, S2). Zero or negative sizes are clamped to a tiny minimum or the
  shape is skipped, with a warning naming the object. A script that sets NaN or infinity gets an ordinary script
  error at that line.
* **Spawn guard** (S3): nesting deeper than 32, or more than 1,000 spawns from scripts' start in one frame, stops
  with an error.
* **`async` in C#** (S6): continuations run on the game's thread, so `await` is safe to use and its exceptions are
  reported like any other.
* **Other threads** (S10): engine calls from them raise a clear error.
* **Constructor errors** (S9): report the real exception, with file and line.
* **A recovery copy** (S4, S5, and C++ crashes). An endless loop or stack overflow **can't be prevented** while
  scripts run inside the editor's process (Unity freezes on a C# endless loop too). So the editor saves a recovery
  copy of unsaved work when Play starts (and every few minutes while you edit), and offers to restore it after a
  crash or force quit. It never overwrites your scene file.

### 2. Lifecycle
| Callback | When |
|---|---|
| `OnStart` | Once, the first time the script is on, on an active object, before its first update. This includes objects activated later and scripts added during Play (S7, S8) |
| `OnEnable` / `OnDisable` | Each time it turns on or off (the script or its object) |
| `OnFixedUpdate(step)` | Every physics step (1/60 s), before the step |
| `OnUpdate(dt)` | Every frame |
| `OnLateUpdate(dt)` | After every `OnUpdate`: for cameras and anything that follows |
| `OnDestroy` | When the script is removed or its object destroyed. Not for the whole scene at Stop |

Triggers and collisions stay as they are. Lua uses `on_start`, `on_fixed_update` and so on; C++ gets the same set.

### 3. Several scripts per object
* One **Scripts** component replaces Lua Script, C# Script and C++ Script. It holds an **ordered list**. Each entry
  has its own permanent id, a language, the script (a Lua file, or a C# / C++ class), enabled, and its property
  values. The same script may appear twice.
* **Order:** objects in Hierarchy order; on each object, the list's order, whatever the language. (Today all Lua
  runs first, then all C#, then all C++.)
* **Inspector:** each script is its own card, with enable, reorder (drag, or Move Up / Down), remove, and open.
  **Add Component** offers every script by name. All of it is undoable.
* **Prefabs:** overrides are merged **per script and per property**, using the entry's id. Without this, changing
  one value on an instance would pin its whole list, and scripts added to the prefab later would never reach it.
* **Old projects:** scenes and prefabs with the three old components load unchanged and become a list in today's
  run order (Lua, C#, C++). They're written in the new form the next time you save.
* **This changes the script API.** `Entity.CSharpScript` and `self.LuaScript` go away. Samples, tests and docs are
  updated; your own scripts need a change only if they use these.

### 4. Scripts finding each other

| Language | Get | Add / remove |
|---|---|---|
| C# | `Entity.GetScript<Health>()`, `GetScripts<T>()`, `TryGetScript(out Health h)` | `AddScript<T>()`, `RemoveScript(script)` |
| Lua | `other:script("health")`, giving that script's functions and variables | `add_script("Scripts/health.lua")`, `remove_script(s)` |
| C++ | `entity.get_script<Health>()` | `add_script<Health>()`, `remove_script(s)` |

Each language finds its **own** scripts. Calling from one language into another isn't included.

### 5. Garbage (S11)
Text is passed to the engine without allocating, checked by a test that expects zero bytes.

### 6. Limits (S12)
A memory cap for Lua (512 MB, then a script error); repeated Console messages collapse into one with a count; a
restart loop stops with an error. C# memory isn't capped.

## Steps (each: tests first for the fault, build, test, commit, push)

| Step | Content |
|---|---|
| 2.1 | Crash fixes: physics values, spawn guard, `async`, threads, constructor errors (S1–S3, S6, S9, S10) |
| 2.2 | The recovery copy |
| 2.3 | Lifecycle callbacks; scripts start when activated or added (S7, S8) |
| 2.4 | The Scripts list: data, loading old files, undo, prefab merging |
| 2.5 | The three runtimes run the list in order; Inspector cards |
| 2.6 | Scripts finding each other |
| 2.7 | No-garbage text passing and the limits |
| 2.8 | Samples and docs (Emberwood uses `GetScript` instead of shared variables); your try-out |

Every case above becomes an automated test.

## Questions
1. **One Scripts list replacing the three script components,** with the API change in section 3: OK?
2. **The callbacks in section 2,** including `OnLateUpdate`: OK?
3. **The recovery copy on by default:** OK? (It's separate from the Autosave preference, which stays off.)

I recommend yes to all three.
