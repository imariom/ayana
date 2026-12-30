# Extending the editor

A package, or a project, can add to the editor in Lua: panels, menu items, Inspector sections, importers and Scene view
tools (D-407).

```
Packages/<id>/Editor/*.lua    a package's
Editor/*.lua                  the project's own, beside Assets
```

The files run in the order of their names, in one environment, when the project opens and again when one of them changes.
They aren't assets, so a game never has them. A smallest panel:

```lua
local count = 3

editor.panel { title = "Posts", draw = function(ui)
    count = ui.number("How many", count, { min = 1, max = 20, step = 1 })
    if ui.button("Place") then
        editor.step("Place Posts", function()
            for i = 1, count do
                editor.create("Cube", vec(i * 2, 0, 0)).name = "Post " .. i
            end
        end)
    end
end }
```

It's in the Window menu, closed until it's chosen there.

## Rules

* Extensions have the sandbox that a game's Lua has: no files but the project's assets, no other programs, no network.
  Each package has a Lua of its own, with 128 MB, and doesn't see the others'.
* Everything from a game's API works, on the scene that's open: `scene.find`, `e.position`, `e:get("Light").intensity`.
  There's no running game, so timers, physics and input do nothing.
* Whatever changes in the scene or in files is undoable. A menu item or a press of a button is one undo step.
  Don't change the scene in every frame of a draw function: that would be a step each time.
* Reading a file changes nothing: `editor.create`, `editor.write` and `editor.set_property` work only in functions.
* A function that raises an error, or takes longer than a second, stops until its files change. The Console and the panel say why.
* Opening another scene starts extensions again, with new variables. `save.set` and `save.get` keep values between sessions,
  for each package by itself, in the project's Library folder.
* Files that change while the game runs are read when it stops.

## What it can add

Each takes a table. A name that isn't in this list is an error.

| Function | Takes |
| --- | --- |
| `editor.panel` | `title`, `icon`, `draw(ui)`: called for every frame that shows it |
| `editor.menu` | `path`: `"Tools/Fence/Close"`, in a menu that's there or a new one; `run()`; `keys`: `"Mod+Alt+F"`, dropped when they're taken; `enabled()` |
| `editor.inspector` | `title`, `icon`, `draw(ui, object)`, and `component = "Light"` or `script = "Packages/<id>/Scripts/gate.lua"`: the objects it's for |
| `editor.importer` | `files = {"csv"}`; `run(file)` with `file.name`, `file.stem` and `file.text`. It returns a table: file names and what's in them, put in the folder of the import. A file that has the name already is replaced |
| `editor.tool` | `name`, `help`, `icon`, `press(hit)`, `drag(hit)`, `release(hit)`, `draw(view, hit)` |

`hit` has `point`, `normal`, `object` (or nil), `alt` and `shift`; it's nil where there's nothing under the mouse. From
press to release is one undo step.

Icons: `activity`, `app-window`, `box`, `camera`, `circle`, `columns`, `component`, `file-code`, `film`, `frame`,
`gamepad`, `gauge`, `grid-2x2`, `hexagon`, `image`, `layers`, `layout`, `lightbulb`, `map`, `move`, `play`,
`pointer-click`, `rectangle`, `rotate-cw`, `rows`, `scroll`, `shield`, `sliders`, `sparkles`, `square`, `sun`,
`text-input`, `toggle`, `type`, `user`, `video`, `volume`, `waves`.

## What it can do

| Function | |
| --- | --- |
| `editor.selection()` | the selected objects, the main one last |
| `editor.select(object)` | also a list of them, or nil |
| `editor.create(what, at)` | a kind of object, or a prefab, model, picture or sound by its path. The kinds: `Empty`, `Cube`, `Sphere`, `Plane`, `Capsule`, `Cylinder`, `Cone`, `Sprite`, `Camera`, `PointLight`, `SpotLight`, `DirectionalLight`, `AudioSource` |
| `editor.step(name, function)` | everything in it is one undo step |
| `editor.property(object, script, name)` | a script's property, its default when it isn't set |
| `editor.set_property(object, script, name, value)` | |
| `editor.assets(kind)` | the paths of the project's assets: all, or those of a kind such as `"Texture"` |
| `editor.write(path, text)` | writes a file in Assets. `assets.read_text` reads one |
| `editor.playing()` | whether the game runs |

## Controls: `ui`

They're drawn in the order they're called. Those with a value return it, and then whether it has just been changed.

| Function | |
| --- | --- |
| `ui.text(s)`, `ui.note(s)`, `ui.heading(s)` | |
| `ui.space()`, `ui.separator()` | |
| `ui.button(label, {icon, tip, disabled})` | true when it's pressed |
| `ui.row(n)` | the next `n` buttons share a line |
| `ui.toggle(label, value, {tip})` | |
| `ui.number(label, value, {min, max, step, tip})` | a slider when its range is small enough for one |
| `ui.field(label, text, {tip})` | changed when it's left or Return is pressed |
| `ui.choice(label, value, {"a", "b"})` | |
| `ui.vector(label, value)`, `ui.color(label, value)` | |
| `ui.asset(label, path, kind)` | |
| `ui.list(items, index)` | rows to pick one from |
| `ui.progress(label, part)` | from 0 to 1 |

## Drawing in the Scene view: `view`

`view.line(from, to, color)`, `view.circle(center, radius, color)` and `view.text(at, text, color)`. A color is `accent`,
`good`, `warning`, `error` or `text`.
