# Mods

Players can add to a finished game that allows it: new objects and scripts, other pictures and sounds, more levels (D-408).

**Project Settings > Game > Allow mods** turns it on (Build Game shows it too) (`mods = on` in `project.ayana`). It's off by default.

## A mod

A mod is a folder in the game's `Mods` folder, named after its id:

```
Mods/ann.hats/
  package.ayana              what it is
  Assets/Scripts/main.lua    runs when the game starts
  Assets/Hat.prefab          its own files
  Replace/Textures/player.png    used instead of the game's Assets/Textures/player.png
```

```
id = ann.hats
name = Hats
version = 1.0
description = A hat for everyone
author = Ann
needs.ben.shapes = 1.0
```

The format is a package's (D-404), so `needs` works the same: a mod without what it needs isn't used, and the log says why.

* **Its own files** are `Mods/<id>/…` to scripts, whoever's they are: `scene.instantiate("Mods/ann.hats/Hat.prefab", vec(0, 1, 0))`.
* **`Scripts/main.lua`** is on an object of its own, `Mod Hats`, which stays when another scene is loaded. It's an ordinary
  script, with `on_start(self)` and `on_update(self, dt)`.
* **`Replace/`** holds files used instead of the game's, by their path in its `Assets`. When two mods replace the same file, the one
  whose id comes later in the alphabet is used. A picture must have the same layout as the one it replaces: a sheet of six
  frames stays a sheet of six frames.

A packaged game holds only the files it uses, so a mod can't count on others of the project.

**What isn't used:** C#, C++, shaders, `.gltf` (use `.glb`), links to other files, and kinds the engine doesn't know. Each is a warning in
the log. Scripts run in the sandbox that the game's own Lua runs in, with no files or programs of the computer.

## Where the folder is

Beside the game's save data; the game makes it the first time it starts. `mods.folder()` gives its path, for a game to show.

To try a mod with a project that isn't packaged: `ayana-player --project DIR --mods FOLDER`, where `FOLDER` holds the mods' folders.

## A mods page in the game

```lua
for i = 1, mods.count() do
    local id = mods.id(i)
    print(mods.name(id), mods.version(id), mods.enabled(id), mods.problem(id))
end
mods.set_enabled("ann.hats", false) -- from the next start
```

A mod that's added is on. `mods.used(id)` says whether it's in this run of the game, `mods.problem(id)` why one that's on isn't.

## Playing together

Players need the same mods, in the same versions, to join each other's games. Others are told that the host has another version of the
game, or other mods.

## For players

A mod can do what the game's scripts can, such as change its save data. Add mods from people you trust.
