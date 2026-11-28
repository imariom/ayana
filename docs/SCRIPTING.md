# Lua scripting (Luau)

Ayana runs gameplay scripts written in [Luau](https://luau.org), a fast, sandboxed dialect of Lua 5.1 with
gradual types and a native `vector` type. Scripts are assets (`Assets/Scripts/*.lua`) attached to objects
with a **Lua Script** component (Inspector > Add Component > Lua Script, or drag a script onto an object in
the Hierarchy).

## Lifecycle

Each object's script runs in its own environment: top-level variables and globals belong to that object.

```lua
local speed = 6              -- per object

function on_start(self)                  -- once, when Play starts (or when spawned)
end

function on_update(self, dt)             -- every frame, before physics; dt in seconds
end

function on_trigger_enter(self, other)   -- a trigger collider started overlapping (either side)
end
function on_trigger_exit(self, other) end

function on_collision_enter(self, other) -- two solid colliders started touching
end
function on_collision_exit(self, other) end
```

* Scripts run in **Play mode** (editor) and in `ayana-player`.
* **Hot reload**: saving a script while playing re-runs the file in every object that uses it. Functions are
  replaced; globals keep their values (top-level assignments run again).
* An error is logged with file and line, and that script **pauses until the file changes**.
* Every call has a **1 second budget**; an endless loop is stopped with an error instead of freezing.

## The API

### Values

* `vec(x, y, z?)` makes a Luau `vector`. Vectors support `+ - * /` and `.x .y .z`.
* `print(...)` / `log(...)` write to the Console, `warn(...)` writes a warning.
* `time()`: seconds since scripting started.
* The standard Luau libraries (`math`, `string`, `table`, `vector`, ...) are available, read-only.

### Entities (`self`, `other`, results of `scene.find`)

| Member | Type | |
|---|---|---|
| `name` | string | get / set |
| `tag` | string | get / set (e.g. "Player", "Enemy"; set in the Inspector) |
| `id` | number | get |
| `active` | boolean | get / set |
| `position` | vector | world position, get / set |
| `local_position` | vector | relative to the parent, get / set |
| `rotation` | number | degrees around Z (2D), get / set |
| `scale` | vector | local scale, get / set |
| `velocity` | vector | needs a Rigidbody 2D in Play mode, get / set |
| `flip_x` | boolean | needs a Sprite Renderer, get / set |
| `parent` | entity or nil | get |
| `e:apply_impulse(v)` | | needs a Rigidbody 2D |
| `e:play(first, count, fps)` | | sprite animation: frames `first .. first+count-1`; restarts only when it changes |
| `e:find_child(name)` | entity or nil | |
| `e:play_sound()` / `e:stop_sound()` | | plays / stops the object's Audio Source (restarts if playing) |
| `e:destroy()` | | removed (with children) at the end of the current update |

Entities compare with `==`. Using an entity after it was destroyed raises an error.

### Libraries

* `input.down(key)`, `input.pressed(key)` (this frame only). Keys: `"a"`..`"z"`, `"0"`..`"9"`, `"space"`,
  `"enter"`, `"escape"`, `"tab"`, `"backspace"`, `"left"`, `"right"`, `"up"`, `"down"`, `"shift"`, `"ctrl"`,
  `"alt"`.
* `input.axis("horizontal" | "vertical")`: -1..1 from the arrows, WASD and the gamepad's left stick.
* `scene.find(name)`: the first object with that name, or nil (inactive objects too).
* `scene.find_tag(tag)` / `scene.find_all(tag)`: the first object / an array of the active objects with a tag.
* `scene.spawn(template, position?)`: copies an object (with its children, components and scripts) next to the
  template and returns it. The copy is made active, so templates can be kept inactive.
* `physics.raycast(from, to)`: nil or `{ entity, point, normal, fraction }`. A ray ignores the shape it starts in.
* `game.view_size()`: the game camera's visible area in world units (vector width, height); use it to pin
  HUD objects to the screen edges. `game.state`: a table every script shares (score, flags).
  `game.restart()`: reloads the scene as it was when Play started (the player: the start scene).
* `audio.play(path, volume?, pitch?)`: plays a sound asset once, e.g. `audio.play("Audio/coin.wav")`.
  WAV, FLAC and MP3. `audio.stop_all()` stops every sound.
* Objects with an **Audio Source** component (clip, volume, pitch, loop, play on start) start playing
  when Play starts if "Play on Start" is set; destroying the object stops its sound.

## Console

Anything typed into the Console that isn't a built-in command runs as Lua. An expression prints its value:

```
> scene.find("Cube").position
0, 0.75, 0
> scene.find("Player").position = vec(0, 3, 0)
```

While editing it works on the edit scene (one undo step per command); in Play mode it runs inside the game.

## Cameras

A Camera component with **Mode 2D** is a 2D game camera: it shows `view_height` world units vertically
(pixel-perfect at the nearest whole art-pixel scale) around its object's position. The Game view and the
player render through the first enabled 2D camera (else the first perspective camera). Make the camera
follow something with a script, and parent HUD sprites to the camera so they move with it.

## Example: the Sandbox platformer

`samples/Sandbox/Assets/Scenes/Main.scene` with the scripts in `Assets/Scripts`:

| Script | On | Does |
|---|---|---|
| `player.lua` | Player | run / jump (ground check with two raycasts), animation, stomp enemies from above, respawn when hurt or falling |
| `camera.lua` | Game Camera | smooth follow, clamped to the level |
| `hud.lua` | HUD (child of the camera) | pins itself to the top-left with `game.view_size()`, shows `game.state.score` with sprite digits |
| `coin.lua` | each Coin (trigger) | bobs; +1 score, sound, destroy |
| `slime.lua` | each Slime (tag Enemy) | patrols around its start |
| `goal.lua` | Goal (trigger) | shows "CLEAR!", restarts after 3 s |
