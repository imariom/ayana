# Lua scripting (Luau)

Ayana runs gameplay scripts written in [Luau](https://luau.org), a fast, sandboxed dialect of Lua 5.1 with
gradual types and a native `vector` type. Scripts are assets (`Assets/Scripts/*.lua`). This page covers
[C#](#c-scripts-m3) and C++ too.

## Scripts on objects

An object can have **any number of scripts**, in any mix of Lua, C# and C++, the same script more than once
included. Each one is a card at the bottom of the Inspector (D-096):

* **Add:** Inspector > Add Component > Lua Script, C# Script or C++ Script, then pick a script or make a new
  one. Dropping a script file on an object in the Hierarchy adds it too.
* **Each card** has its own on / off checkbox and property values, and its ⋮ menu has **Move Up**, **Move
  Down**, **Open Script** and **Remove Script**. You can also drag a card by its title to another place.
* **Order:** scripts run object by object in Hierarchy order, and on each object from the top card down,
  whatever their language. This holds for every callback.
* Everything is undoable. With several objects selected, a change reaches the same script on each of them.
* **Prefabs:** an instance keeps what you changed, script by script and property by property, and follows the
  prefab for the rest, scripts added to the prefab later included (D-095).

Projects saved before this (one script per language) open unchanged, with their old run order (Lua, C#, C++),
and are written in the new form when you next save.

## Scripts finding each other

A script can reach the others, on its own object or any other, and add or remove them (D-097). Each language
finds **its own** scripts: Lua doesn't see C# scripts, nor the other way round. (Components, `game.state` and
object tags work across languages.)

**Lua.** Another script is its top-level variables and functions:

```lua
local health = other:script("health")      -- by name, or "Scripts/health.lua"; nil if it has none
if health then
    health.damage(10)                      -- its function (call it with a dot: it has no hidden self)
    print(health.hp, health.properties.max)
end

local shield = self:add_script("Scripts/shield.lua")   -- starts at once, and is returned
self:remove_script(shield)                             -- or by name: self:remove_script("shield")
```

**C#.** By class, base class or interface:

```csharp
Health? health = other.GetScript<Health>();            // the first, or null
if (other.TryGetScript(out IDamageable? target)) target.Damage(10);
foreach (Buff buff in Entity.GetScripts<Buff>()) { }   // all of them, in the list's order
Shield? shield = Entity.AddScript<Shield>();           // starts at once
if (shield != null) Entity.RemoveScript(shield);
```

A field that holds another script keeps working through a [hot reload](#c-scripts-m3): it points at the new
object. Scripts inside a list, array or dictionary aren't carried over; look those up again.

**C++** (`<ayana/module/Module.h>`):

```cpp
if (Health* health = other.get_script<Health>()) health->damage(10);
std::vector<Buff*> buffs = entity.get_scripts<Buff>();
Shield* shield = entity.add_script<Shield>();          // registered with AYANA_BEHAVIOUR
entity.remove_script(shield);
```

**Don't keep a C++ script pointer.** It is only good until that script is removed or destroyed, or the module is
rebuilt (a hot reload doesn't run `onStart` again). Call `get_script` where you use it.

**A function of any script, in any language (D-425).** `other:call("open_door")` (C# `other.Call("open_door")`, C++
`other.call("open_door")`) runs the function by that name in each of the object's scripts that has it, and says whether
one did. One name does for all three: it finds `open_door` in Lua, a public `OpenDoor` in C#, and `openDoor` in C++
(registered with `AYANA_METHOD`). The function gets the object, as from a UI button. To send a value, use
[events](#timers-and-events-m3-g-d-176).

**The rules, in all three:**

* A script is found as soon as it's on the object's list, even before its first update, switched off, or on an
  inactive object. Such a script exists (its variables and functions work) but gets no callbacks until it's
  switched on. In particular its `on_start` may not have run yet: set up what others read at the top of the file
  or in the constructor, or in `on_enable`, not in `on_start`. (Every script is enabled before any starts.)
* **Adding** a script during Play enables and starts it before the call returns (on an inactive object, when
  the object is activated). A script that keeps adding itself is stopped with an error.
* **Removing** a script disables it at once: it gets no more callbacks. `on_destroy` runs, and a C# or C++
  object is released, when the current callbacks are done, so a script may remove itself.
* Outside Play (the editor's Console), `add_script` and `remove_script` change the object's list and
  `script()` returns nil.

## Lifecycle

Each script on an object runs in its own environment: top-level variables and globals belong to it alone.

```lua
local speed = 6              -- per object

function on_enable(self)                 -- each time it turns on (enabled, on an active object)
end
function on_start(self)                  -- once, the first time it's on, before its first update
end
function on_update(self, dt)             -- every frame, before physics; dt in seconds
end
function on_fixed_update(self, step)     -- before each physics step; step is always 1/60 s
end
function on_late_update(self, dt)        -- every frame, after physics and every on_update (cameras, followers)
end
function on_disable(self)                -- each time it turns off, including just before it's destroyed
end
function on_destroy(self)                -- removed, or its object destroyed (only if it was ever on)
end

function on_trigger_enter(self, other)   -- a trigger collider started overlapping (either side)
end
function on_trigger_exit(self, other) end

function on_collision_enter(self, other) -- two solid colliders started touching
end
function on_collision_exit(self, other) end

function on_scene_loaded(self, path)     -- after scene.load / load_additive, once the new scene's scripts started
end
```

**A frame, in order** (D-094): scripts are matched to the scene (new ones created, switched ones enabled or
disabled, removed ones destroyed), then `on_update`; then the physics steps, each with `on_fixed_update` just
before it (none, one or several, depending on the frame's length); triggers and collisions; `on_late_update`.

**When a script starts:** the first time it's enabled on an active object, whether that's when Play starts, when
the object is spawned or activated, or when the script is added during Play. A change made during a frame takes
effect when scripts are next matched, at the start of the following frame; spawned copies start at once.
`on_enable` always comes before `on_start`, and every new script is enabled before any of them starts, so they
can find each other. Stopping Play doesn't call `on_disable` or `on_destroy`.

An **inactive object** doesn't update, draw or collide. Activating it again gives it fresh physics bodies (at
rest).

* Scripts run in **Play mode** (editor) and in `ayana-player`.
* **Hot reload**: saving a script while playing re-runs the file in every object that uses it. Functions are
  replaced; globals keep their values (top-level assignments run again).
* An error is logged with file and line, and that script **pauses until the file changes**. In the editor's
  Console the row shows the location (`player.lua:12`); click it to open the script at that line in your
  script editor (Preferences > External Tools, e.g. `code -g {file}:{line}:{col}`).
* Saving a script shows its status at the bottom of the editor: "player.lua reloaded · 2 ms", or
  "player.lua: 1 error" (click it to open the error). Outside Play mode the file is compiled, not run, so
  syntax errors appear as soon as you save.
* Every call has a **1 second budget**; an endless loop is stopped with an error instead of freezing.

## The API

Every function below is declared once in C++ (`engine/scripting/include/ayana/scripting/Api.h`) and described,
with its documentation, in the reflection manifest the build writes (`build/<preset>/ayana-manifest.json`,
D-053). The C# and C++ bindings and the Luau type definitions are generated from that manifest (D-054).

**Types.** The build writes Luau type definitions for the whole API, every component included
(`build/<preset>/generated/bindings/luau/ayana.d.luau`). Scripts may add types and `--!strict`:

```lua
--!strict
function on_update(self: Entity, dt: number)
    local sprite = self.SpriteRenderer   -- SpriteRenderer? (nil without one)
    if sprite then sprite.fps = 12 end
end
```

`ayana-luau-check --definitions ayana.d.luau Scripts/*.lua` type-checks scripts against them (misspelled
functions and properties, wrong argument types, read-only properties like `id`).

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
| `rotation` | number | degrees around Z (2D), get / set; setting it keeps the rotation around X and Y |
| `rotation_3d` | vector | degrees around X, Y and Z in world space (3D), as in the Inspector, get / set |
| `forward`, `right`, `up` | vector | the way it faces (its -Z), its right side and its top, in world space, one unit long, get |
| `scale` | vector | local scale, get / set |
| `velocity` | vector | needs a Rigidbody 2D in Play mode, get / set |
| `flip_x` | boolean | needs a Sprite Renderer, get / set |
| `parent` | entity or nil | get |
| `e:look_at(point, up?)` | | turns it so `forward` points at a world position, its top toward `up` (Y if left out) |
| `e:apply_impulse(v)` | | needs a Rigidbody 2D |
| `e:cut_cloth(from, to)` | bool | cuts its Cloth along the line between two points in the world (D-462); what's no longer held falls. True when something came apart |
| `e:break_at(point, push?)` | bool | breaks its Breakable there (D-293); its loose pieces go off at `push` units a second |
| `e:play(first, count, fps)` | | sprite animation: frames `first .. first+count-1`; restarts only when it changes |
| `e:find_child(name)` | entity or nil | a direct child |
| `e:children()` | list of entities | its direct children, in order |
| `e:play_sound()` / `e:stop_sound()` | | plays / stops the object's Audio Source (restarts if playing) |
| `e:destroy()` | | removed (with children) at the end of the current update |
| `e:emit(count)` | | emits particles now from its Particle Emitter 2D, or next frame from its Particle Emitter 3D (default 1) |
| `e:restart_particles()` | | starts its Particle Emitter 2D again from nothing: the burst, and a one-shot's duration |
| `e:particle_count()` | number | the live particles of its Particle Emitter 2D |

**3D rotation (D-228).** `rotation_3d` is the Inspector's three angles: Z turns first, then X, then Y. X reads back as -90
to 90, so a rotation can come back written another way; with X at 90 or -90, Y and Z turn around the same axis, and it all
reads as Z. To turn something steadily, keep the angles in your own variables and set them. To move the way an object
faces: `self.position += self.forward * speed * dt`. C#: `Rotation3d`, `Forward`, `LookAt(point, up)`; C++:
`rotation_3d()`, `forward()`, `look_at(point, up)`.

Entities compare with `==`. Using an entity after it was destroyed raises an error.

### Components

Every component in the Inspector is available by its type name, with its fields under their C++ names
(the Inspector shows them as words: `pixelsPerUnit` is "Pixels/Unit"):

```lua
local sprite = self.SpriteRenderer          -- nil if the object has none
sprite.fps = 12
sprite.color = {x = 1, y = 0.5, z = 0.5, w = 1}
self.MeshRenderer.material.roughness = 0.2  -- nested structs work in place
self.MeshRenderer.part = "Wheel"                            -- one part of its model, by name; "" is all of it
self.MeshRenderer.materialAsset = "Materials/bricks.material" -- a material file, used instead
self.Collider2D.shape = "Circle"            -- enums by name

if not self:has("Light") then
    local light = self:add("Light")         -- returns the component (the existing one if any)
    light.intensity = 4
end
self:remove("Rotator")                      -- true if there was one
```

| C++ field type | Lua value |
|---|---|
| bool, numbers | boolean, number |
| string, asset paths | string (`"Textures/player.png"`) |
| vec2, vec3 | vector (`vec(x, y, z)`; vec2 ignores z) |
| vec4, quat, colors | table `{x =, y =, z =, w =}` (or `{a, b, c, d}`) |
| enum | its value's name (`"Dynamic"`) |
| entity reference | entity or nil |
| nested struct | a live reference to it |
| list | a copy as an array; assign a whole array to change it |

A component value is a live reference: it reads and writes the component each time, and raises an error
once the component or its entity is gone. Adding or removing a component during Play rebuilds the object's
physics bodies, and changes to `RigidBody2D` and `Collider2D` fields and to `EntityInfo.layer` take effect from
the next frame, keeping the object's speed (D-131): `self.RigidBody2D.gravityScale = 0` makes it float.
Type names: `Transform`, `SpriteRenderer`, `MeshRenderer`, `Tilemap`, `Light`, `CameraComponent`, `RigidBody2D`,
`Collider2D`, `CharacterController2D`, `CameraFollow2D`, `Parallax2D`, `AudioSource`, `Rotator`, `EntityInfo`, `Light2D`, `ParticleEmitter2D`.
(Transform and EntityInfo can't be removed.) Scripts aren't components: finding, adding and removing them from
code has [its own functions](#scripts-finding-each-other). `LuaScript`, `CSharpScript` and `NativeScript` are
gone (D-096).

### 2D lights and particles

A 2D camera's `ambientColor` is the light everywhere (white means unlit) and `bloomStrength` adds a halo to
whatever is brighter than white. The halo covers the same share of the picture in a small Game view, full screen
and on a Retina or 4K screen. `Light2D` is a point light: its `radius` grows with the object's scale (by the larger
of the two, like a circle collider). A 3D camera has `bloomStrength` too: bright reflections and sprites with a
`brightness` above 1 glow there.

**Shadows** (D-141):

* Turn on a Light 2D's `shadows` and it is blocked by every **Shadow Caster 2D** and every tile layer with
  **Casts Shadows** on.
* A Shadow Caster 2D takes its shape from the object's Collider 2D (**Use Collider**), or has its own: Box,
  Circle, Capsule or Polygon (`points`, in the object's space). The shape turns and scales with the object.
* The far half of a caster, as seen from the light, is in its own shadow. So the side of a crate facing away from
  a lamp is dark, and the shadow carries on behind it.
* A light inside a caster, such as a lamp inside a house, lights around it.
* The light's `softness` (0 is sharp) widens the edge with distance from the caster. `shadowStrength` below 1 lets
  some light through.

**Normal maps** (D-278): a Sprite Renderer's **Normal Map** is a picture laid out as its texture, saying which way
each pixel faces (OpenGL's convention: green is up; Laigter and SpriteIlluminator make them). Set the picture's
import settings to **Holds: Normal map**. A Tilemap has one for its tileset too (D-458). Its pixels then turn toward the lights, which stand their **Height** in
front of the sprites (lower lights from the side more), and the normal map turns and flips with the sprite. Sprites
without one are lit as before.
* Shadows are built on the CPU each frame, for lights that reach the view, so moving casters such as characters
  work at once. In C#: `Light2D.Shadows`, `Entity.ShadowCaster2D`.
* **In the editor:** the **Edit Shape** tool (the shield, on the Scene view's tool strip while such an object is selected) edits a caster's own shape like
  a collider's. On a polygon, drag a point, double-click an edge to add one, and press Delete to remove the
  selected point (three stay). An object with both a collider and a caster of its own gets a Collider | Shadow
  switch. **View > Show > Shadow Casters** outlines every caster. Each change is one undo step. A sprite's `emissive` (0 to 1) keeps it bright in
the dark, `brightness` above 1 makes it bloom, and `blend = "Additive"` makes it add light.

```lua
local light = self.Light2D
light.intensity = 1.5 + math.sin(time()) * 0.2

local sparks = scene.find("Hit Sparks")     -- an emitter with rate 0, in World space
sparks.position = self.position
sparks:emit(18)
```

In C#: `Entity.Light2D is Light2D light`, `Entity.ParticleEmitter2D`, `Entity.Emit(18)`. In C++:
`entity.emit(18)`. Particles are visual only: gameplay and playtest reports never depend on them.

What a **Particle Emitter 2D** can do (D-088, D-138):

* **Emitting:**
  * a **Rate** per second, and a **Burst** at the start, repeated every **Burst Interval**;
  * **Max Particles** caps it;
  * **Prewarm** starts a looping effect in full swing.
* **One-shot effects:** turn **Loop** off and the emitter emits for **Duration** seconds, then stops. **When
  Done** decides what happens in Play once the last particle is gone: Nothing (ready for `restart_particles()`),
  Disable the object, or Destroy it. An explosion is a Burst with Loop off and When Done set to Destroy.
* **Space:**
  * **Local:** particles move, turn and scale with the object, as a torch on a swinging sign should.
  * **World:** particles stay where they were born.
  * Either way, the spawn shape and particle sizes follow the object's scale.
* **Spawn Shape:**
  * **Box** (Spawn Area);
  * **Circle** (inside Spawn Radius);
  * **Ring** (on its edge).
  Particles leave along **Direction** ± **Spread**, or **Outward** from the middle of the shape.
* **Motion:** **Speed**, **Gravity** (it pulls down in the world even on a turned local emitter) and **Drag**.
* **Rotation:**
  * **Start Angle** and **Spin**, each a range;
  * **Align to Direction** turns a particle so its top points where it's going: rain, sparks.
* **Over a particle's life:**
  * color and size go from **Start** to **End**;
  * with **Use Middle**, they go through **Middle Color** and **Middle Size** at **Middle At** (0 to 1). That is
    how a flame fades in, glows, then fades out: a Start Color with alpha 0.

In the editor (D-139):

* **Starting points:**
  * **Create > Effects** makes a new object from Fire, Smoke, Sparks, Rain, Magic, Dust or Explosion.
  * The emitter card's ⋮ menu has **Start From** for an existing emitter. It keeps the emitter's texture, sheet,
    seed and order.
  * Either way it is one undo step.
* **Preview:** the card's **Preview** row and a chip in the Scene view's corner (while an emitter is selected) show
  the live count, such as `33 / 64`, with **Restart** and **Pause / Play**. Restart replays a burst or one-shot.
  Pause holds the edit-mode preview and is never an undo step.
* **Max Particles hint:** when the rate and lifetime need more than Max Particles, the card says how many they need.
* **Gizmo:** the Scene view outlines the spawn shape (box, circle or ring), turned and scaled with the object.

**Sorting layers** (D-214) decide what's drawn in front, before **Order** does. List them in File > Project Settings >
Sorting Layers, from back to front, and pick one on a Sprite Renderer, tile layer, Particle Emitter 2D, Water 2D or world
UI Canvas. Scripts set it by name: `sprite.sortingLayer = "Characters"`, or `SpriteRenderer.SortingLayer` in C#.

* **Sort by Y** on a layer draws what's lower on the screen in front, so a character passes behind a tree and in front of
  it with no script. **Order** still wins within the layer: leave it the same on everything that should sort by Y.
* **The feet decide.** A sprite sorts by its pivot; set **Y Sort Offset** when the feet are somewhere else (-0.5 for half a
  unit below). An emitter has the same field: a torch's flame takes the torch's feet. A tile sorts by its bottom edge.
* Without layers, everything is in Default and only **Order** counts.

**Water 2D** (D-143) makes a rectangle reflect what's above it: ponds, rivers, wet floors.

* **Add it** to the water's sprite (Add Component > Rendering > Water 2D) and it takes the sprite's size and order.
  Or add it to an empty object and set **Size**. The top edge is the waterline. The rectangle scales with its
  object.
* **What it shows:** everything above the waterline, mirrored, as far up as the water is deep. That includes
  things above the top of the screen, lights and shadows, because the band is drawn a second time from a camera
  mirrored about the waterline. Other water isn't drawn into a reflection, so reflections never recurse.
* **Fields:**
  * **Tint** multiplies the reflection; its alpha is the reflection's opacity.
  * **Strength** is how clear the reflection is at the waterline.
  * **Fade** is how much opacity is lost per unit of depth. It also limits how high the mirrored band reaches,
    so stronger fade costs less.
  * **Ripple Size**, **Ripple Length** and **Ripple Speed** move the reflection sideways in waves. Size 0 keeps it
    still.
  * **Order** draws it over sprites with the same order or lower, and under the rest.
  * **Shape: Ellipse** keeps the reflection to the oval inside the rectangle, for a round pond.
  * **Reflect From Order** leaves out sprites below that order. The default reflects everything. In a top-down
    game, set it above the ground's order, so the grass beyond the pond isn't mirrored into it.
* **Where nothing is reflected, the water underneath shows.** The reflection covers the water only where something
  was drawn above it, and glows (additive sprites, fire) add their light.
* **Cost:** each visible surface draws its band again, at half resolution and at most 2048 pixels a side, so the
  cost follows the reflection's area on screen. A surface out of view costs nothing.
* **In the editor**, a selected Water 2D shows its rectangle, a heavier waterline, and dashed lines up to where its
  reflection reaches.
* **In C#:** `Entity.Water2D` with the same fields, for example `water.RippleSpeed = 2;` during a storm.

### Game UI

UI elements are objects with UI components ([UI.md](UI.md)), so scripts change them like any other:

```lua
self.UiText.text = "Coins: " .. coins
scene.find("Health Bar").UiProgressBar.value = health / 5
scene.find("Pause Menu").active = true
```

The `ui` library (`UI` in C#, `ui::` in C++) does the same by name: `ui.set_text("Coins", ...)`,
`ui.set_value("Health Bar", 0.5)`, `ui.show("Pause Menu")`, `ui.hide(...)`, `ui.text(...)`, `ui.value(...)`,
`ui.set_frame(...)`, `ui.find(...)`. See [UI.md](UI.md#the-ui-helper).

Buttons, toggles, sliders and text inputs call a method you name (On Click, On Value Changed, On Submit) on a
target's scripts, in any language: Lua `function name(self, sender)`, C# `public void Name()` or
`Name(Entity sender)`, C++ a method registered with `AYANA_METHOD`. The sender is the element: read its value
with `sender.UiSlider.value`. See [UI.md](UI.md#events-calling-your-scripts).

### Properties

A script can declare tunable values. The Inspector shows them on the script's card, and each object
can override them (an accent bar marks an override; the reset button restores the script's value):

```lua
properties = {
    speed = 6.0,            -- number
    jump_speed = 12.0,      -- shown as "Jump Speed"
    can_double_jump = true, -- boolean
    greeting = "hi",        -- string
    spawn_offset = vec(0, 1, 0),
    volume = range(0.8, 0, 1),  -- a number from 0 to 1: a slider
    lives = range(3, 1, 9, 1),  -- in steps of 1
}

function on_update(self, dt)
    self.velocity = vec(input.axis("horizontal") * properties.speed, self.velocity.y, 0)
end
```

* The editor reads the table **without running the script**, so the values must be literals (numbers,
  booleans, strings, `vec(x, y, z)`, `range(value, min, max, step)`); anything else stays usable at run time but isn't shown.
* Each object's overrides are saved in the scene, and only those: changing a default in the script changes
  every object that didn't override it.
* In Play, the overrides replace the defaults in `properties` right after the script loads, before
  `on_start` (and again after a hot reload).
* **Sliders:** `range(value, min, max)` shows a slider with a number box beside it. When the script runs it's just the
  value: it doesn't limit what the script sets. In C# it's `[Range(min, max)]` on a field, in C++ `AYANA_PROPERTY_RANGE`.
  A range that's very wide for a slider (over 720, or over 20 with steps below 1) stays a box.
* **While playing,** the Inspector shows each property as the script has it now, and changing one there changes it in the
  running script at once, in Lua, C# and C++. As with every change made in Play, Stop brings the scene's values back,
  unless **Keep Scripts' Values After Play** is on.

### Libraries

* `input.down(key)`, `input.pressed(key)`, `input.released(key)` (the last two this frame only). Every key has a
  name; see "Input" below.
* `input.axis("horizontal" | "vertical")`: -1..1 from the arrows, WASD, the left stick and the d-pad (built-in
  input actions; see "Input actions" below).
* `scene.find(name)`: the first object with that name, or nil (inactive objects too).
* `scene.find_tag(tag)` / `scene.find_all(tag)`: the first object / an array of the active objects with a tag.
* `scene.spawn(template, position?)`: copies an object (with its children, components and scripts) next to the
  template and returns it. The copy is made active, so templates can be kept inactive.
* `physics.raycast(from, to, ignore?, layers?, triggers?)`: nil or `{ entity, point, normal, fraction }` for the
  first collider on the way. A ray ignores the shape it starts in. **Triggers are skipped** unless `triggers` is
  true (D-129), so a ground check doesn't count a coin. `ignore` skips one object, usually `self`.
* `physics.overlap_circle(center, radius, ignore?, layers?, triggers?)` and
  `physics.overlap_box(center, size, angle?, ignore?, layers?, triggers?)`: an array of the objects whose
  colliders are inside, nearest first: "what's in reach of this sword swing?" `size` is a vector (width,
  height), `angle` is in degrees.
* `layers` (all of them by default) picks the collision layers a query looks at, whatever those layers collide
  with: `physics.layer("Ground")` for one, added together for several:
  `physics.raycast(a, b, self, physics.layer("Ground") + physics.layer("Platforms"))`.
* `physics.gravity()` and `physics.set_gravity(v)`: gravity in world units per second squared, (0, -20) unless
  **File > Project Settings > Physics** says otherwise (D-132). A change lasts until Play stops or the game
  restarts, and wakes resting objects so they feel it.
* **Smooth motion (D-133):** a moving Rigidbody 2D is drawn between its last two physics steps, so it glides on
  120 and 144 Hz screens. `position` in `on_update` and `on_late_update` reads that drawn place, at most 1/60 s
  behind the body; `on_fixed_update`, rays and collisions use the body itself. Turn **Interpolate** off on a body
  that must sit exactly on step positions.
* **Moving platforms (D-134):** a **Kinematic** Rigidbody 2D moved by setting `position` (or `rotation`) glides
  there over the next physics step, so whatever stands on it rides along. A jump of more than 5 units in one frame
  is a teleport. Setting `velocity` works too. Its `velocity` reads how fast it is going (D-136). A controller
  that sets its own `velocity` every frame, like the Sandbox's `player.lua`, cancels what friction would pass on,
  so it adds the velocity of what it stands on:
  ```lua
  local hit = physics.raycast(feet, feet - vec(0, 0.25, 0), self)
  local carried = hit and hit.entity.velocity.x or 0
  self.velocity = vec(move * speed + carried, self.velocity.y, 0)
  ```
* A Collider 2D is a Box, Circle, Capsule or **Polygon** (`points`, in the object's space), for slopes and odd shapes.
  A polygon may be concave, but its edges can't cross. Edit it with the **Edit Shape** tool, as a polygon shadow.
  However it's built, two objects get one `on_collision_enter` when they first touch and one exit when they part.
* **Sprites in a sheet:** pick the image in Assets and choose **Open Sprite Slicer** in the Inspector. It finds the
  sprites by grid or by transparent gaps; drag their edges and pivots, and give them collision shapes under **Shapes**.
  A Sprite Renderer with 1 column and 1 row then shows them by **First Frame**.
* **One Way** on a Collider 2D makes a platform you jump up through and land on; it turns with its object.
  **Continuous** on a Rigidbody 2D keeps small fast objects (arrows, bullets) from passing through moving ones.
* `game.view_size()`: the game camera's visible area in world units (vector width, height); use it to pin
  HUD objects to the screen edges. `game.state`: a table every script shares (score, flags).
  `game.restart()`: restarts the whole game: the scene as it was when Play started (the player: the start
  scene), whatever `scene.load` did since. To replay a level, use `scene.load(scene.current())`.
  `game.quit()`: ends the game after this frame (the player exits; in the editor, Play stops).
* **Game time, pause and slow motion (M3-G, D-175).** `game.set_time_scale(s)` makes game time run at `s` (1
  normal, 0.3 slow motion, 0 stopped) and `game.pause()` / `game.resume()` stop and restart it; both apply from the
  next frame. Game time drives `dt`, physics, particles and sprite animation. `on_update` still runs while paused,
  with `dt` 0, so a script can resume on a key; game UI and sounds carry on. `game.delta()` is this frame's game
  seconds (the `dt` of `on_update`), `game.unscaled_delta()` the real ones, `game.time()` the game seconds played
  so far, `game.frame()` the frame count (1 in the first `on_update`), and `game.time_scale()` / `game.paused()`
  read the state. `time()` stays real seconds. A restart resets all of it. In C# and C++:

  | Lua | C# | C++ |
  |---|---|---|
  | `game.pause()` / `game.resume()` / `game.paused()` | `Game.Pause()` / `Game.Resume()` / `Game.Paused()` | `game::pause()` / `game::resume()` / `game::paused()` |
  | `game.set_time_scale(0.3)` / `game.time_scale()` | `Game.SetTimeScale(0.3f)` / `Game.TimeScale()` | `game::set_time_scale(0.3f)` / `game::time_scale()` |
  | `game.delta()` / `game.unscaled_delta()` | `Game.Delta()` / `Game.UnscaledDelta()` | `game::delta()` / `game::unscaled_delta()` |
  | `game.time()` / `game.frame()` | `Game.Time()` / `Game.Frame()` | `game::time()` / `game::frame()` |
* **Chance (D-425).** `game.random()` is a number from 0 to just under 1, `game.random(a, b)` one from `a` to just under
  `b`, and `game.random_int(1, 6)` a whole number, both ends included (C# `Game.Random`, `Game.RandomInt`; C++
  `game::random`, `game::random_int`). All scripts share it, so a playtest with `--seed` goes the same way in each
  language. Lua's `math.random` still works, with chance of its own.
  | `game.quit()` | `Game.Quit()` | `game::quit()` |

* **Game feel (D-279).** `game.hit_stop(seconds, scale?)` stops game time (or runs it at `scale`) for `seconds` of
  real time, then goes on at the time scale: a hit lands harder for a tenth of a second of it. `obj:squash(amount,
  seconds?)` squashes an object (0.3: wider and flatter, as on landing; -0.3: taller and thinner, as on a jump),
  keeping its area, and springs it back to its own scale over `seconds` (0.25), wobbling a little. With
  `camera.shake`, that's most of what makes a hit feel like one:

  | Lua | C# | C++ |
  |---|---|---|
  | `game.hit_stop(0.08)` | `Game.HitStop(0.08f)` | `game::hit_stop(0.08f)` |
  | `self:squash(0.3)` | `Entity.Squash(0.3f)` | `self().squash(0.3f)` |

* **Rewind and ghosts (D-285).** `obj:record(seconds)` keeps an object's last seconds of game time: where it was, its
  turn, scale and velocity (`0` stops). `obj:rewind(seconds)` puts it back as it was then and forgets what came after;
  called every frame while a key is held, it plays the object backwards, and it says how far it went. `obj:ghosts(count,
  every?, alpha?)` shows fading copies of its sprite where it was, `every` seconds apart (0.1), behind it:

  ```lua
  function on_start(self) self:record(5) self:ghosts(4, 0.15) end
  function on_update(self, dt)
      if input.down("r") then self:rewind(dt * 2) end -- back at twice the speed
  end
  ```

  ```lua
  function on_update(self, dt)
      if input.pressed("escape") then
          if game.paused() then game.resume() else game.pause() end
          ui.show("Pause Menu", game.paused())
      end
  end
  ```
* `audio.play(path, volume?, pitch?)`: plays a sound asset once, e.g. `audio.play("Audio/coin.wav")`.
  WAV, FLAC and MP3. `audio.stop_all()` stops every sound.
* Objects with an **Audio Source** component (clip, volume, pitch, loop, play on start) start playing
  when Play starts if "Play on Start" is set; destroying the object stops its sound. It can also be heard from where
  the object is (see [Placed sounds](#placed-sounds-d-209)).

### Placed sounds (D-209)

An Audio Source's **Space** says where it's heard from:

* **Everywhere** (the default): always the same volume; **Pan** moves it left or right.
* **Position 2D**: from its object, for 2D games. Its depth doesn't count, and left and right are the screen's.
* **Position 3D**: from its object in all directions; left and right are the listener's own.

A placed sound is at full volume up to **Near Distance** and silent from **Far Distance** on. **Falloff** is how it
gets quieter in between: Natural drops quickly at first, like real sound; Linear drops evenly. Selecting the object
shows both distances as circles in the 2D Scene view.

It's heard from the game camera. Put an **Audio Listener** on another object, such as the player, to hear it from there.

**Surroundings** (D-366): an **Audio Zone** makes placed sounds echo, or muffles them, while the listener is in it: `cave.AudioZone.echo = 0.8`. An Audio Source's
**Wall Muffle** says how muffled it is when a collider stands between it and the listener. Sounds played Everywhere are never changed.

```lua
-- A waterfall that's only heard nearby (or set this in the Inspector).
function on_start(self)
    self.AudioSource.space = "Position2D"
    self.AudioSource.farDistance = 12
    self:play_sound()
end
```

### Timers and events (M3-G, D-176)

**Timers** call a function later, on game time: they slow with `game.set_time_scale` and stop while the game is
paused. `timer.after(seconds, fn)` calls it once (0: at the start of the next frame); `timer.every(seconds, fn)`
calls it every `seconds` until cancelled, at most once a frame. Both return the timer; `timer.cancel(t)` stops it.
Due timers run at the start of the update, before `on_update`, earliest first.

**Events** connect scripts that don't know each other, in any language: `events.on(name, fn)` adds a handler,
`events.off(handler)` removes it, and `events.emit(name, value?)` calls every handler of that name **at once**, in
the order they were added, and returns how many ran. The value is nil, a boolean, a number, a string, a vector or
an entity. A table can't cross languages: send its parts, or a string (Lua's `json` comes with save data).

A timer or handler belongs to the script that started it: it goes when that script is destroyed or removed. One
whose script is paused after an error is skipped. A hot reload of C# or C++ code drops that language's timers and
handlers (their functions were in the old code), with a warning; start them again in the new code.

```lua
-- coin.lua
function on_trigger_enter(self, other)
    events.emit("coin", 10)
    self:destroy()
end

-- hud.lua
local score = 0
function on_start(self)
    events.on("coin", function(points) score += points end)
    timer.every(1, function() ui.set_text("Time", tostring(game.frame())) end)
end
```

| Lua | C# | C++ |
|---|---|---|
| `timer.after(2, fn)` | `Timers.After(2, () => ...)` | `timer::after(2, [] { ... })` |
| `local t = timer.every(0.5, fn)` | `TimerHandle t = Timers.Every(0.5, ...)` | `timer::Handle t = timer::every(0.5, ...)` |
| `timer.cancel(t)` | `t.Cancel()` | `t.cancel()` |
| `local h = events.on("coin", function(v) ... end)` | `var h = Events.On("coin", v => ...)` (`v` is a `Value`) | `auto h = events::on("coin", [](const Value& v) { ... })` |
| `events.off(h)` | `h.Off()` | `h.off()` |
| `events.emit("coin", 10)` | `Events.Emit("coin", 10)` | `events::emit("coin", 10)` |

C#'s class is `Timers`, not `Timer`: game projects import `System.Threading`, which has a `Timer`. A C# or C++
`Value` tells what it holds (`v.Type` / `v.kind()`) and gives it as `AsNumber`, `AsString`, `AsBool`, `AsVector`,
`AsEntity` (C++: `as_number()`, ...).

### Waiting (M3-G)

Code that waits reads top to bottom: a door that opens, waits, and closes. **Lua:** `run(fn, ...)` starts `fn` as a
coroutine that may wait; it runs at once, up to its first wait. Inside it, `wait(seconds)` waits game time (none
or 0: until the next frame), `wait_frames(n)` waits n updates whatever the time scale, and `wait_until(fn)` waits
until `fn()` is true, checking at the start of each update (not at all if it already is). **C#:** the same with
`await` in an `async` method: `Wait.Seconds`, `Wait.Frames`, `Wait.Until`. **C++** has no waiting yet (C++20
coroutines may come later): the same with callbacks, `timer::after`, `timer::frames` and `timer::until(condition,
fn)`.

Waiting code continues at the start of the update, with the timers, before `on_update`. It belongs to the script
that started it: it never continues once that script is destroyed or removed, or paused after an error. Waiting
outside `run()` (in `on_update` itself, or the Console) is an error.

| Lua | C# | C++ |
|---|---|---|
| `run(function() ... end)` | `async void Open() { ... }`, called | the steps as callbacks |
| `wait(1.5)` | `await Wait.Seconds(1.5);` | `timer::after(1.5, [this] { ... });` |
| `wait_frames(3)` | `await Wait.Frames(3);` | `timer::frames(3, [this] { ... });` |
| `wait_until(function() return self.ready end)` | `await Wait.Until(() => ready);` | `timer::until([this] { return ready; }, [this] { ... });` |

```lua
function on_trigger_enter(self, other)
    run(function()
        self.SpriteRenderer.firstFrame = 1 -- the open door's cell
        self.Collider2D.enabled = false
        wait(2)
        wait_until(function() return #physics.overlap_box(self.position, vec(1, 2), 0, self) == 0 end)
        self.SpriteRenderer.firstFrame = 0
        self.Collider2D.enabled = true
    end)
end
```

### Loading scenes (M3-G, D-178)

Levels, menus and HUDs are scenes. A script switches between them with the `scene` library: Lua `scene.load(path)`,
C# `Scene.Load(path)`, C++ `scene::load(path)`; paths are asset paths such as `"Scenes/Level2.scene"`.

* **`scene.load(path)`** reads the file at once (a missing or broken scene is an error right there) and switches
  after the current update: the scene's objects are destroyed, so their scripts' `on_destroy` runs and their timers,
  handlers and waiting code go with them; the new scene's objects are made and their scripts start (`on_enable`,
  then `on_start`, in Hierarchy order); then **`on_scene_loaded(path)`** runs on every script. If a frame asks for
  several loads, the last one wins.
* **What carries on:** objects marked **`keep_on_load`** (Lua `self.keep_on_load = true`, C# `Entity.KeepOnLoad`,
  C++ `entity.set_keep_on_load(true)`), with everything under their root object, and their scripts' state,
  timers and handlers; Lua's `game.state`; game time, the time scale and pause; the frame count.
* **`scene.load_additive(path)`** adds a scene's objects (a HUD, a room) to the current one, then calls
  `on_scene_loaded`; **`scene.unload(path)`** removes them again (false if it isn't loaded; an error for the main
  scene). Copies spawned from an added scene's top-level objects go with it. A `scene.load` removes added scenes
  too.
* **`scene.current()`** is the main scene's path; **`scene.is_loaded(path)`** says whether a scene is the main one
  or added (asked for this frame counts).
* **`game.restart()`** in the same frame wins over a load: it restarts the whole game from its first scene.
* **In the editor**, loads happen in the Play copy: Stop brings back the scene you were editing.

```lua
-- On a door object: the next level when the player walks in. The player is kept, with its score.
function on_trigger_enter(self, other)
    if other.tag == "Player" then
        other.keep_on_load = true
        scene.load("Scenes/Level2.scene")
    end
end
```

### Loading ahead (TODO 0.12, D-206)

Textures and models load when they're first drawn, and a big one can stall that frame. **`assets.preload(path)`** loads
them ahead on worker threads while the game goes on: everything a scene or prefab names, its prefabs', animators' and
clips' textures included, or a single texture or model. **`assets.progress(path)`** goes from 0 to 1. C#
`Assets.Preload` / `Assets.Progress`, C++ `assets::preload` / `assets::progress`. A missing asset is an error; a broken
picture counts as done and is reported in the log.

```lua
function on_start(self)
    assets.preload("Scenes/Level2.scene")
end

function on_update(self, dt)
    local done = assets.progress("Scenes/Level2.scene")
    print(`loading {math.floor(done * 100)}%`)
    if done >= 1 then scene.load("Scenes/Level2.scene") end
end
```

Going on before it's ready is fine: whatever is drawn then waits for its own file. The scene file itself is still read
by `scene.load`, in one go. Textures a script sets by name aren't in the scene: preload them by path. Headless runs
draw nothing, so progress is 1 at once.

### Data files and textures from scripts (TODO 6.2, D-375)

**`assets.read_text(path)`** gives the text of a data file in Assets (`.json`, `.csv`, `.tsv`, `.txt`, `.xml`, `.toml`, `.yaml`, `.strings`): prices, waves, dialogue. Packaged games have these files. A
missing one is an error; `assets.exists(path)` asks first. C# `Assets.ReadText`, C++ `assets::read_text`.

**`texture.create(name, width, height, smooth?)`** makes a texture to draw into and gives its name (`made:` and yours), which goes wherever a texture's path does. **`texture.fill`** colors a
rectangle, **`texture.set_pixel`** one pixel, **`texture.pixel`** reads one, and **`texture.remove`** takes the texture away. (0, 0) is the top left. Changes show in the same frame, and each
texture that changed is uploaded once a frame, however many calls there were. Textures last until the game stops, also over `scene.load`.

```lua
local shop = json.decode(assets.read_text("Data/shop.json"))
print(shop.bread.price)

function on_start(self)
    local map = texture.create("map", 48, 16)
    texture.fill(map, 0, 12, 48, 4, vector.create(0.3, 0.6, 0.3))
    texture.set_pixel(map, 2, 11, vector.create(1, 0.85, 0.3))
    self.UiImage.texture = map
end
```

### Prefabs, objects and pools (M3-G, D-179)

* **`scene.instantiate(path, at?, rotation?, parent?)`** makes a copy of a prefab asset (`"Prefabs/Bullet.prefab"`),
  active, at `at` in world space, turned `rotation` degrees, under `parent`; its scripts start right away, like
  `scene.spawn`'s. C# `Scene.Instantiate(path, at, rotation, parent)`, C++ `scene::instantiate(...)`. The file is
  read once per run, then copied. An unreadable prefab, or a path that isn't a `.prefab`, is an error. The first copy
  takes the prefab's name; the next ones are "Bullet (1)", "Bullet (2)"...
* **`e:destroy(delay?)`** destroys now (at the end of the update) or after `delay` seconds of game time: it waits
  while paused and goes with the timers, at the start of an update.
* **`e:set_parent(parent?)`** moves the object under another one (none: the top of the Hierarchy), keeping where it
  is in the world. An error if that would put it under itself.
* **`scene.find_with(component)`**: every active object with that component, in Hierarchy order.
* **`e.exists`**: false once the object is destroyed. It's the one member a destroyed object still answers (the
  others are an error), so check it before using an object you kept from an earlier frame.
* **Pools** reuse objects instead of making and destroying them. Lua `pool.new(source)`, C# `new Pool(source)`, C++
  `Pool{source}`; `source` is a prefab path or a template object. `get(at?)` returns a released object switched
  back on (moved to `at`), or a new one; `release(e)` switches it off and keeps it; `available()` counts what's
  waiting. A reused object's scripts get `on_enable` again (at the next frame), not `on_start`: reset it there.

```lua
local bullets = pool.new("Prefabs/Bullet.prefab")

function on_update(self, dt)
    if input.pressed("space") then
        local b = bullets:get(self.position) -- its script sets its speed in on_enable
        timer.after(1, function() bullets:release(b) end) -- back in the pool after a second
    end
end
```

### Saving (M3-G, D-172, D-180)

Two ways to keep progress between runs, the same in every language:

* **Values by key** (settings, the level reached, a high score): `save.set(key, value)` with a boolean, number,
  string or vector (nil removes it), `save.get(key, default)`, `save.has(key)`, `save.remove(key)`. They're written
  when the game stops, or now with `save.flush()`. C# `Save.Set / Get / Has / Remove / Flush` (`Get` returns a
  `Value`); C++ `save::set / get / ...`.
* **Save files** (slots, a whole game state): `save.write(name, text)`, `save.read(name)` (nil if there's none),
  `save.remove_file(name)`. Names are letters, digits, `-`, `_` and `.`. Any text; JSON is usual: Lua has
  `json.encode(value, pretty?)` and `json.decode(text)`, C# `System.Text.Json`, C++ any JSON library.

Every write goes to a temporary file first and then replaces the old one, so a crash leaves the old save or the new
one, never half. **Where:** a shipped game saves per user (`%APPDATA%\<game>`, `~/Library/Application
Support/<game>`, `~/.local/share/<game>`); the editor's Play mode and headless playtests save in
`<project>/Library/SaveData`, so testing never touches a player's saves. **Run > Clear Save Data** empties it;
`--save-dir DIR` points the player elsewhere.

```lua
function on_start(self)
    local text = save.read("slot1")
    local state = if text then json.decode(text) else {level = 1, coins = 0}
    game.state.coins = state.coins
    scene.load(`Scenes/Level{state.level}.scene`)
end

function save_game(level)
    save.write("slot1", json.encode({level = level, coins = game.state.coins}))
end
```

`json.encode` writes tables with keys 1 to n as arrays and tables with string keys as objects (keys sorted, so the
text is the same every time); vectors become `[x, y, z]`; `null` reads back as nil.

### Multiplayer (TODO 7.1, D-401)

One computer hosts the game and decides what happens; the others join it. The same scripts run on all of them.

```lua
net.host(4)                          -- up to 4 players, this one too, on port 7777
net.join("192.168.1.20")             -- or "play.example.com:7777"; a password and a name can follow
events.on("net_ready", function(me) end)             -- the scene is shared, here too: when the game starts, and after each scene.load
events.on("net_player_joined", function(player) end) -- a number; net.player_name(player)
events.on("net_player_left", function(player) end)
events.on("net_ended", function(why) end)            -- this computer isn't in the game anymore
```

`net.leave()` leaves. `net.address()` is what the others in the room type to join a host. If `net.host` or `net.join` returns false, `net.problem()` says why. Without a multiplayer game everything here
answers as for a game with one player who hosts, so one script does for both.

**What everyone sees.** An object is shared when it has a **Network Object** component. Where it is always is; what else is, you choose there.
The host makes them, from prefabs, and gives each to a player:

```lua
local function make_hero(player)
    if not net.is_host() then return end
    local hero = scene.instantiate("Prefabs/Hero.prefab", vec(0, 1, 0))
    net.set_owner(hero, player)
    net.set(hero, "health", 100)      -- a value of the object: number, text, true or false, vector
end

function on_start(self)
    events.on("net_ready", function() -- who's there already, also in the next scene
        for i = 1, net.player_count() do make_hero(net.player_at(i)) end
    end)
    events.on("net_player_joined", make_hero)
end
```

`net.get(hero, "health", 0)` reads it, everywhere. Only the host sets values, makes or destroys shared objects and loads scenes: put that behind
`net.is_host()`. For a player who joined, `net.set` and `destroy` do nothing to a shared object, and `scene.instantiate` of one and `scene.load` are errors.
`game.restart()` at the host starts again for everyone, and nobody leaves.

**A player's object.** Its scripts read that player's input, at the host too. So a script that moves a character in `on_fixed_update` is ready for
several players as it is:

```lua
function on_fixed_update(self, dt)
    local move = input.action_axis("move")
    self.CharacterController2D.velocity = vec(move * 6, self.CharacterController2D.velocity.y, 0)
end
```

The player's own computer runs it at once, and the host has the last word. For the two to agree, movement must be in `on_fixed_update` and come
from input and the object only: not from `on_update`'s `dt`, `math.random`, or the camera. What else it needs, the player sends along, at most 10 numbers or
vectors: `net.set_input("yaw", yaw)` in `on_update`, and `net.input(self, "yaw", 0)` where it's used. On an object of another player, on a computer
that isn't the host, nothing is held. Its place arrives from the host.

Menus, cameras and everything else without a Network Object read this computer's input. `net.mine(self)` tells a player's own object from the others':
the camera follows that one.

**Messages** are for what happens once:

```lua
net.send("open", door)                      -- to the host
events.on("net:open", function(door)        -- "net:" and the name
    local player = net.sender()             -- check that they may
    net.send_all("opened", door)            -- the host, to everyone and itself; net.send_to(player, name, value) to one
end)
```

A value is what an event can have, a shared object included. Someone can change their copy of the game, so the host should check what a message asks for.

**Trying it.** In the editor, Run > Players or the Network panel (Window > Network) sets how many play. With 2 to 4, Play hosts the game in the Game
view and opens a window for each of the others, who join it. They play the scene as it's on screen, saved or not. The panel shows each player's ping,
and its Lag and Lost sliders make the connection worse while you play. What the others log is in the Console, after "Player 2:".

Without the editor, `ayana-player --project Game --host` and `ayana-player --project Game --join 127.0.0.1` start in a multiplayer game without its menu.
`--server [PORT]` runs the game for others with no window or player, until it's stopped. `--name`, `--password` and `--players` go with them.
`net.simulate(150, 5)` makes the connection bad: what this computer sends takes 150 ms longer, and 5% of it gets lost.

Players on the same network can join by address. Over the internet the host's port (UDP) must be open to them.

In C# it's `Net.Host(4)`, `Net.Set(hero, "health", 100)`, `Net.Get(hero, "health", 0).AsNumber`; in C++ `net::host(4)`, `net::set(hero, "health", 100)`,
`net::get(hero, "health", 0).as_number()`.

### Input (M3-G, D-181)

The same functions in every language (C# `Input.Down`, `Input.MouseWorld`, ...; C++ `input::down`, ...).

* **Keys:** `input.down(key)`, `pressed(key)`, `released(key)`, and `input.any_pressed()` (any key, mouse button or
  pad button this frame: "press any key"). Names: `"a"`..`"z"`, `"0"`..`"9"`, `"f1"`..`"f12"`, `"space"`,
  `"enter"`, `"escape"`, `"tab"`, `"backspace"`, `"delete"`, `"insert"`, `"home"`, `"end"`, `"page_up"`,
  `"page_down"`, the arrows `"left"`, `"right"`, `"up"`, `"down"`, punctuation (`"minus"`, `"equals"`,
  `"left_bracket"`, `"right_bracket"`, `"backslash"`, `"semicolon"`, `"apostrophe"`, `"comma"`, `"period"`,
  `"slash"`, `"grave"`), `"caps_lock"`, `"num_lock"`, `"scroll_lock"`, `"print_screen"`, `"pause"`, and the keypad
  `"kp0"`..`"kp9"`, `"kp_period"`, `"kp_divide"`, `"kp_multiply"`, `"kp_minus"`, `"kp_plus"`, `"kp_enter"`.
  `"shift"`, `"ctrl"`, `"alt"` and `"super"` mean either side; `"left_shift"`, `"right_ctrl"`, ... one. Names
  ignore case; an unknown name is an error.
* **Mouse:** `input.mouse_down(button)`, `mouse_pressed`, `mouse_released` with `"left"`, `"right"`, `"middle"`,
  `"x1"`, `"x2"`. `input.mouse_position()` is in screen pixels from the top left (the Game view's, in the editor);
  `input.mouse_world()` is the world point under it, through the game's 2D camera; `input.mouse_delta()` is this
  frame's motion in pixels (it keeps coming while the cursor is locked); `input.wheel()` is this frame's scroll
  (`y` up, `x` sideways).
* **Gamepads:** pads are numbered 1 to 4 in the order they connect, and a pad keeps its number until it
  disconnects. `input.pad_count()`, `input.pad_connected(n)`. `input.pad_down(button, pad?)`, `pad_pressed`,
  `pad_released` with `"a"`, `"b"`, `"x"`, `"y"` (by position: bottom, right, left, top), `"back"`, `"guide"`,
  `"start"`, `"left_stick"`, `"right_stick"`, `"left_shoulder"`, `"right_shoulder"`, `"dpad_up"`, `"dpad_down"`,
  `"dpad_left"`, `"dpad_right"`. Without `pad`, any pad. `input.pad_axis(axis, pad?)`: `"left_x"`, `"left_y"`,
  `"right_x"`, `"right_y"` (-1 to 1, y down as the pad reports it), `"left_trigger"`, `"right_trigger"` (0 to 1).
  `input.pad_stick("left" | "right", pad?)` is the stick as a vector, **y up**, with a round dead zone of 0.2
  already taken out (0 inside it, then rising smoothly to 1). `input.rumble(low, high, seconds, pad?)` shakes a pad
  (every pad without `pad`) with the low- and high-frequency motors from 0 to 1; false if none can.
* **Cursor:** `input.set_cursor_visible(bool)` and `input.set_cursor_locked(bool)` (hidden and held in the window,
  for mouse-look; `mouse_delta` still reports motion), with `input.cursor_visible()` / `cursor_locked()`. The
  player applies both. In the editor, as in Unity, a hidden cursor is hidden over the Game view, and a locked one is
  locked while the Game view has focus: Play gives it focus, **Escape** frees the mouse (the game sees the key too),
  and a click on the Game view gives it back. Pause and switching to another app free it as well (D-272). A new run
  starts visible and unlocked.

```lua
function on_update(self, dt)
    local move = input.pad_stick("left")
    if input.down("a") then move = vec(-1, move.y, 0) end
    if input.down("d") then move = vec(1, move.y, 0) end
    self.position += vec(move.x, move.y, 0) * 5 * dt
    if input.mouse_pressed("left") or input.pad_pressed("a") then
        local target = input.mouse_world()
        shoot_towards(target)
        input.rumble(0.3, 0.6, 0.15)
    end
end
```

Headless playtests inject input too: `--hold KEY@START[-END]` (also `mouse_left`, `pad_a`, `pad2_b`,
`pad_left_x=0.5`), `--mouse X,Y@T` (screen pixels) and `--wheel [DX,]DY@T`.

### Input actions (M3-G, D-173, D-182)

Name what the player does ("jump", "fire", "move") in **File > Project Settings > Input** and bind each to keys,
mouse buttons and gamepad controls; scripts read the action, and players can rebind it. Three are built in:
`horizontal` and `vertical` (axes) and `move` (a vector), from the arrows, WASD, the left stick and the d-pad. An
action with the same name replaces one.

* **Kinds:** a *button* takes one control per binding; an *axis* one control or two (`"a/d"`: negative /
  positive); a *vector* a stick (`"pad_left_stick"`) or four controls (`"a/d/s/w"`: left / right / down / up).
* **Bindings:** key names as above, `"mouse_left"` ..., `"pad_a"` ..., pad axes `"pad_left_x"` ...
  (`"-pad_left_y"` flips one: stick y points down), `"pad_left_stick"` / `"pad_right_stick"`. A trigger bound to a
  button counts past half. Gamepad controls read any pad, or those of one player.
* **Reading:** `input.action_down(name)`, `action_pressed`, `action_released` (any kind: an axis or vector counts
  past half), `input.action_axis(name)` (-1 to 1; a button reads 0 or 1) and `input.action_vector(name)` (at most 1
  long, so a keyboard diagonal is no faster than a straight line; y up). An action has several bindings and reads
  the one pushed farthest. `input.axis(name)` is `action_axis`.
* **Several players on one machine** (D-453): each of these takes a player's number (1 to 4) last, and then only reads their devices:
  `input.action_vector("move", 2)`. At first each has the gamepad of their number, and the first one the keyboard and the mouse too.
  `input.set_devices(player, devices)` changes it: `"keyboard"`, `"keyboard_left"` and `"keyboard_right"` (two on one keyboard), `"mouse"`, `"pad1"` to
  `"pad4"`, or several with commas. `input.devices(player)` gives them back, and `input.last_device()` where something was pressed this frame, for a
  screen where players join.
* **Rebinding** (a controls menu): `input.binding_count(name)`, `input.binding(name, slot)` (slots from 1),
  `input.rebind(name, slot, binding)` (`binding_count + 1` adds one, `""` removes it),
  `input.reset_bindings(name?)`, and `input.last_pressed()`: the binding of the key, mouse button or pad button
  that went down this frame. Rebinds are kept in save data, so they last between runs; Run > Clear Save Data
  forgets them. Save keys starting with `@` are the engine's.

```lua
local listening = false

function on_update(self, dt)
    local move = input.action_vector("move")
    self.position += vec(move.x, move.y, 0) * 5 * dt
    if input.action_pressed("jump") then jump(self) end

    -- Controls menu: "press a key for Jump".
    if listening then
        local key = input.last_pressed()
        if key ~= "" then
            input.rebind("jump", 1, key)
            listening = false
        end
    end
end
```

In project.ayana an action is one line: `action.jump = button: space, pad_a`.

### Camera and screen (M3-G, D-183)

The game shows its **main camera**: the one `camera.set_main(object)` picked (until the scene changes), else the
first enabled camera. C# `Camera.SetMain`, `Screen.Fade`, ...; C++ `camera::set_main`, `screen::fade`, ...

* `camera.main()`: that camera's object. `camera.screen_to_world(pixels)` and `camera.world_to_screen(point)`
  convert through the game's 2D camera (screen pixels from the top left, like `input.mouse_position`).
* **In 3D**, `camera.screen_ray(pixels)` gives the ray into the scene from a screen point: its `origin`, and its `direction`, one
  unit long. `camera.world_to_screen(point)` works there too, and gives (-1, -1) for a point behind the camera.
  ```lua
  local ray = camera.screen_ray(input.mouse_position())
  local t = -ray.origin.y / ray.direction.y            -- where it meets the ground, y = 0
  if t > 0 then marker.position = ray.origin + ray.direction * t end
  ```
* **On a split screen** (D-452: cameras with a Screen Size less than all of it), the functions that take a point of the screen go through the camera
  whose part it's in. `camera.at(pixels)` is that camera's object. `camera.world_to_screen(point, camera)` goes through one of them.
* `camera.set_zoom(z)` / `camera.zoom()`: a zoom on top of the camera's own View Height (2 shows half as much); it
  lasts across scene loads. A pixel-perfect camera zooms in whole art-pixel steps.
* `camera.shake(strength, seconds)`: shakes up to `strength` world units, easing out over `seconds` of game time
  (it stops while the game is paused); `camera.shaking()`. A new shake replaces the last; `shake(0, 0)` stops.
* `screen.fade(alpha, seconds, color?)`: covers the screen up to `alpha` (0 clear, 1 covered) in `color` (0 to 1;
  black at first, then the last one used), over everything including the UI. Fades run on real time, so they work
  in a pause menu, and carry on across scene loads. `screen.fade_alpha()`, `screen.fading()`, `screen.size()`.

* **Following:** a **Camera Follow 2D** beside the Camera moves it after its **Target**, with no script: Offset, Smoothing
  (seconds), a Dead Zone the target moves in freely, and Bounds it never shows anything outside of (TODO 1.8, D-218). It
  runs after `on_late_update`. Scripts change it like any component:
  `camera.main().CameraFollow2D.target = scene.find("Boss")`.
* **Parallax:** a **Parallax 2D** on a background, or on a parent of several, makes it pass by at its own pace: Scroll 1 like
  the level, less for far away, 0 stays in view, more than 1 for the foreground (TODO 1.8, D-219). Repeat X and Repeat Y
  repeat its sprites and tiles without end. Place it where it should be when the camera looks straight at it. Only the
  game's picture moves: `transform.position`, colliders, clicks and the Scene view stay where it was placed.

```lua
-- A scene transition: fade out, load, fade in (the new scene's script fades back).
run(function()
    screen.fade(1, 0.4)
    wait(0.4)
    scene.load("Scenes/Level2.scene")
end)

function on_scene_loaded(self, path) screen.fade(0, 0.4) end

function on_collision_enter(self, other) if other.tag == "Enemy" then camera.shake(0.3, 0.25) end end
```

### Tweens (M3-G, D-184)

A tween moves a field of an object to a value over game time, eased: `tween.to(target, field, value, seconds,
options?)`, C# `Tween.To(target, field, value, seconds, ease:, delay:, plays:, yoyo:, onDone:)`, C++
`tween::to(target, field, value, seconds, {.ease, .delay, .plays, .yoyo, .on_done})`.

* **Fields:** `"position"`, `"rotation"` (degrees), `"scale"`, each with `".x"`, `".y"`, `".z"`; or any number or
  vector field of a component, `"Component.field"`, with `".x"` .. `".w"` (or `".r"` .. `".a"`) for one part:
  `"SpriteRenderer.color.a"`, `"Light2D.intensity"`, `"UiRect.position"`. A number goes to a number field or a part;
  a vector to a vector field (a color keeps its alpha). Anything else is an error.
* **Options:** `ease` (`"linear"` by default, `"in"`, `"out"`, `"in_out"`, `"back"`, `"bounce"`, `"elastic"`: the
  UI tweens' curves), `delay` (seconds before it starts; it starts from wherever the field is then), `plays` (1 by
  default; 0 plays forever), `yoyo` (every other play runs back), `on_done` (called once at the end).
* `tween.to` returns the tween's id (C#: a `TweenHandle`, C++: a `tween::Handle`): `tween.stop(id)` leaves the
  field where it is, `tween.finish(id)` jumps to the end and calls `on_done` now, `tween.running(id)`;
  `tween.stop_all(object)` stops every tween on an object.
* Tweens run on game time, at the start of each update after the timers (so `on_update` sees where they are),
  stop while paused, and slow with the time scale. A tween ends quietly (no `on_done`) when its object is
  destroyed, and stops when the script that started it goes.

```lua
function collect(coin)
    tween.to(coin, "position", coin.position + vec(0, 1, 0), 0.3, {ease = "out"})
    tween.to(coin, "SpriteRenderer.color.a", 0, 0.3, {on_done = function() coin:destroy() end})
end

function on_start(self)
    tween.to(self, "scale.y", 1.1, 0.4, {plays = 0, yoyo = true, ease = "in_out"}) -- breathe forever
end
```

### Music and volume (M3-G, D-185)

* **Music:** `music.play(path, fade?)` plays a track looping in the Music group. It carries on across scene loads,
  and asking for the track that's already playing changes nothing, so every level's script can simply ask for its
  music. A different track crossfades over `fade` seconds (real time, so it carries on in a pause menu).
  `music.stop(fade?)`, `music.current()` (`""` when none), `music.playing()`, `music.set_volume(v)` /
  `music.volume()` (the track's own volume, under the group's). C# `Music.Play`, C++ `music::play`.
* **Volume groups** for a settings menu: `audio.set_volume(group, v)` / `audio.volume(group)` with `"master"`
  (everything), `"music"`, `"effects"` or `"voice"`, 0 to 1. Keep them in save data to remember them. An Audio
  Source picks its group in the Inspector (Effects by default); `audio.play_in(group, path, volume?, pitch?)` plays
  a one-shot in a group (`audio.play` uses Effects).
* **Audio Sources from code:** `self:play_sound()`, `stop_sound()`, `sound_playing()`; changing
  `self.AudioSource.volume` or `pitch` applies to the sound that's playing.
* **Left and right:** `self.AudioSource.pan`, -1 to 1, for a source heard everywhere.
* A game's volumes and music end with it: game.restart and the editor's Stop put every group back to full.

```lua
-- Every level asks for its music; going between two levels with the same track doesn't restart it.
function on_start(self) music.play("Audio/forest.ogg", 1.5) end

-- A settings menu's sliders.
function on_music_slider(value)
    audio.set_volume("music", value)
    save.set("music_volume", value)
end
```

### Animated 3D models (D-261)

Add an **Animator 3D** next to a Mesh Renderer that shows a glTF model with animations in it. It plays one of them, **Clip**, and fades to another
when that changes. **Speed**, **Loop** and **Fade** are fields too.

```lua
function on_update(self, dt)
    self.Animator3D.clip = if vector.magnitude(self.velocity) > 0.5 then "Run" else "Idle"   -- fades by itself
    if input.pressed("space") then self:play_clip("Jump", 0.1) end                  -- from its start, over 0.1 seconds
end
```

A model with morph targets (D-454), a face that smiles or blinks, is changed by its clips and by scripts, with or without an Animator 3D. What a script sets
counts in place of the clip's, until it's given back.

```lua
self:set_morph("Smile", 1)         -- 0 none of it, 1 all of it
print(self:morph("Blink"))         -- how much there is, whoever says so
self:clear_morph("Smile")          -- the clip's again; without a name, all of them
print(self:morph_name(1))          -- the first one's name; "" after the last
```

For more than a few clips, give it an **Animator** instead (Assets > New Animator, then the Animator panel): states and the transitions between them, with
the same functions as in 2D (D-262).

```lua
function on_update(self, dt)
    self:set_anim_float("speed", vector.magnitude(vec(self.velocity.x, 0, self.velocity.z)))  -- a state that blends Idle, Walk and Run by it
    if input.pressed("space") then self:trigger_anim("jump") end
end

function on_animation_event(self, name)                                               -- an event of a clip, set in the Animator panel
    if name == "step" then audio.play("Audio/step.wav") end
end
```

A **layer** plays on part of the body, such as waving while walking. **Root Motion** makes the steps in the clips move the object, or its Character
Controller 3D.

**Reaching and looking** go on top of whatever plays, for one frame at a time (D-263):

```lua
self:reach_for("Hand Right", door.position, 1)          -- bends the arm; 1 is how much of it shows
self:look_toward("Head", friend.position, 0.8, 60)      -- turns by at most 60 degrees
```

A **Foot Placement** next to the Animator 3D puts the feet on slopes and steps: name the two ankle joints.

`clip_time()` and `clip_length(name)` say how far it is, and `joint_position(name)` where a joint is in the world. To keep an object in a hand, put it under
the character, with a **Joint Follower** that names the joint.

### 3D physics (D-252)

An object with a **Rigidbody 3D** and a **Collider 3D** falls, bounces and is pushed; with only a Collider 3D it stands in the way.
`velocity`, `mass`, `apply_impulse`, `apply_force`, `contact_count()`, `contact()`, `contact_with()` and the trigger and collision
callbacks work as in 2D. For 3D alone:

* `self.angular_velocity_3d`: degrees a second around each world axis. `self:apply_torque_3d(torque)`, from `on_fixed_update`.
* `physics.raycast_3d(from, to, ignore?, layers?, triggers?)` and `physics.cast_sphere(from, to, radius, ...)`: nil or
  `{ entity, point, normal, fraction }`. `physics.overlap_sphere(center, radius, ...)` and
  `physics.overlap_box_3d(center, size, rotation?, ...)`: the objects there, nearest first.
* `physics.gravity_3d()` and `physics.set_gravity_3d(gravity)`: (0, -9.81, 0) unless Project Settings says otherwise.

A **Character Controller 3D** is moved by its script, and does the rest: walls, stairs, slopes, platforms, pushing. Add it with Add
Component, and it comes with a capsule collider that has the object's position at its feet.

```lua
function on_update(self, dt)
    local c = self.CharacterController3D
    local move = input.action_vector("move") * 4
    local v = vec(move.x, self.velocity.y, -move.y)
    if c.onGround and input.action_pressed("jump") then v.y = 5 end
    self.velocity = v
end
```

```lua
-- What's under the mouse?
local ray = camera.screen_ray(input.mouse_position())
local hit = physics.raycast_3d(ray.origin, ray.origin + ray.direction * 100)
if hit and input.mouse_pressed("left") then hit.entity:apply_impulse(ray.direction * 5, hit.point) end
```

### 2D physics: forces, joints, casts, contacts, materials (M3-G, D-187)

* **Forces:** `self:apply_force(force, at?)` and `self:apply_torque(t)` act over the next physics step, so call
  them from `on_fixed_update` to keep pushing; `self:apply_impulse(impulse, at?)` and
  `self:apply_angular_impulse(i)` change the velocity at once. A world point `at` off the center also turns the
  body. `self.angular_velocity` (degrees a second, counter-clockwise) reads and sets the turning speed;
  `self.mass` comes from the colliders' density and size. A Rigidbody 2D also has Angular Damping.
* **Joints:** the **Joint 2D** component joins an object to another (Connected To) or to a point in the world.
  *Hinge* turns about the anchor (doors, wheels; Use Limits, Use Motor); *Distance* keeps a length; *Spring*
  springs back to its length (Frequency, Damping Ratio); *Rope* is never longer than its length. Auto Length takes
  the anchors' distance when the joint is made. A Break Force above 0 breaks it when pulled harder: it switches
  itself off. Change its fields during Play and it's made again. `self:joint_angle()` (a hinge, degrees) and
  `self:joint_length()`.
* **Joints in 3D** (D-364): the **Joint 3D** component, with the same names where it has the same settings, and the kinds *Fixed*, *Ball* and *Slider* besides.
  Limits, motors, springs and lengths can change during Play and the joint goes on from where it is: `self.Joint3D.motorSpeed = -1` turns a lift around.
  `self:joint_angle()` is a hinge's and `self:joint_length()` a slider's way or the anchors' distance. A joint that broke has `self.Joint3D.enabled` false.
* **Timelines** (D-365): a **Timeline** component plays a cutscene laid out in the Timeline panel. `self:play_timeline(from?)`, `self:stop_timeline()`,
  `self:finish_timeline()` (skips to the end), `self:timeline_playing()` and `self:timeline_time()`. The names on its Events track arrive with
  `events.on("name", function(who) ... end)`, and `"timeline_finished"` at its end; `who` is the timeline's object.
* **Shape casts:** `physics.cast_circle(from, to, radius, ignore?, layers?, triggers?)` and
  `physics.cast_box(from, to, size, angle?, ...)` return the first hit like `raycast` (`entity`, `point`, `normal`,
  `fraction`): a fat ray, for "does the player fit there".
* **Contacts:** `self:contact_count()`, `self:contact(i)` and `self:contact_with(other)` give the other object,
  the point and the normal (pointing away from the other object, the way this one is pushed). In
  `on_collision_enter(self, other)`, `self:contact_with(other)` says where and which way they met.
* **Physics materials:** Project Settings > Physics > Materials names friction, bounciness and density sets; a
  Collider 2D's Material picks one instead of its own values.

```lua
function on_collision_enter(self, other)
    local c = self:contact_with(other)
    if c and c.normal.y > 0.7 then land(self) end -- hit from above: standing on it
end

function on_fixed_update(self, dt)
    if input.action_down("thrust") then self:apply_force(vec(0, 30, 0)) end
end
```

### Characters (TODO 1.5, D-215)

A **Character Controller 2D** moves an object where its script says, instead of by forces. It slides along walls, walks up
slopes and steps, stays on the ground going down them, and rides moving platforms. Adding one in the Inspector also adds
the Rigidbody 2D and the Collider 2D it needs. Set its velocity; the rest is done for you:

```lua
function on_fixed_update(self, dt)
    local c = self.CharacterController2D
    local speed = input.axis("horizontal") * 6
    local up = if c.onGround and input.action_down("jump") then 11 else c.velocity.y
    c.velocity = vec(speed, up, 0)
end
```

* **Velocity is relative to the ground:** on a moving platform, 0 stands still on it. `self.velocity` is the same value.
  Gravity is added for you; a wall, the ground or a ceiling takes away the part it stops. Nothing else slows it
  down, so set the sideways speed every step, as above. Forces and impulses are for Dynamic bodies, not for characters.
* **What it touches:** `onGround`, `ground` (the object it stands on), `groundNormal`, `onCeiling`, and `onWall` (-1 left,
  1 right, 0 none), as of the last physics step. `on_collision_enter` is only called for Dynamic bodies it meets, not for
  walls and floors. Triggers work as for any other body.
* **Max Slope** is the steepest ground it walks on; steeper is a wall. **Step Height** is the highest ledge it climbs.
* **Push Force** is how hard it pushes Dynamic bodies. 0 makes them walls.
* **Fall Through** lets it drop through One Way platforms while it's on.
* **Gravity Scale 0** is for top-down games: no falling and no ground, only sliding along walls.
* A Box collider gets slightly rounded corners, and a Polygon moves as the box around it. Setting `position` moves it
  there at once, through anything.

### Tilemaps (M3-G, D-188)

Methods on an object with a **Tilemap**, for destructible and generated levels (C# `map.SetTile(...)`, C++
`map.set_tile(...)`):

* `map:tile(x, y, layer?)`: the tile at a cell, an index into the tileset (row by row from the top left), or -1.
  A layer can have its own Tileset, set in the Inspector; its tiles are numbers in that one.
  `layer` is a layer's name; without one, the first layer.
* `map:set_tile(x, y, tile, layer?)` (-1 erases), `map:fill_tiles(x0, y0, x1, y1, tile, layer?)` (a rectangle,
  corners inclusive), `map:flood_fill(x, y, tile, layer?)` (the touching cells with the same tile; empty space up to
  one cell past the layer's tiles; returns how many changed), `map:clear_tiles(layer?)`, `map:tile_count(layer?)`.
* `map:set_terrain(x, y, name, layer?)` and `map:fill_terrain(x0, y0, x1, y1, name, layer?)` paint with one of the
  tileset's **terrains** (TODO 1.10, D-222): each cell gets the edge, corner or middle tile that fits, and so do the cells
  around it. `""` erases the same way. `map:terrain(x, y, layer?)` is the name at a cell, or `""`.
* **Areas** (D-283): `map:paint_area(x0, y0, x1, y1, name)` makes a rectangle an area of the tileset's, such as "Forest"
  ("" for none), and its rules paint every layer they name; `map:area(x, y)` says which one a cell is. An area's rules
  are set up in the Tile Palette (its pine button), a line each: `terrain Ground Grass` (that terrain on that layer),
  `scatter Decor 12 13 chance 0.3 spacing 1 inside 1` (tiles inside it, apart), `edge Decor 30 chance 0.5` (on its edge),
  `top Decor 16 17 chance 0.5 spacing 1` (on the cell above it: flowers on the ground, seen from the side) and
  `solid Decor` (that layer collides). The same cells always give the same level.
* **World streaming** (D-288) needs no script: a World Streamer brings a folder of cell scenes in and out around an
  object or the camera, and cells' scripts start and stop with them, as with `scene.load_additive`.
* `map:cell_at(point)` is the cell a world point is in; `map:cell_center(x, y)` the world point at a cell's middle.
  Both follow the map's position, rotation and scale.
* `map:cell_distance(x0, y0, x1, y1)` counts the steps from side to side between two cells, and `map:cell_neighbor(x, y, side)`
  is the cell on the other side of a side, from 1 to 4, or to 6 on a hexagonal grid (D-377).
* A layer with Collision: its colliders follow the changes before the next physics step (made again once a frame
  however many tiles changed), so digging a hole lets things fall through.

```lua
function on_collision_enter(self, other)
    if other.tag == "Bomb" then
        local map = scene.find("Level")
        local c = map:cell_at(other.position)
        map:fill_tiles(c.x - 1, c.y - 1, c.x + 1, c.y + 1, -1, "Ground") -- a 3 x 3 hole
    end
end
```

### Shapes and paths (TODO 6.6, D-379)

For an object with a **Shape 2D**. Distances and places are in the world, whatever the object's scale. A closed path goes round and round; an open one stops at its ends.

```lua
local track = scene.find("Track")
local along = 0

function on_fixed_update(self, dt) -- a platform (Kinematic Rigidbody 2D) that goes back and forth
    along += speed * dt
    if along < 0 or along > track:path_length() then speed = -speed end
    self.position = track:path_position(along)
end
```

| Function | What it does |
|---|---|
| `e:path_length()` | how long the path is, or the way around the shape |
| `e:path_position(d)`, `e:path_direction(d)` | the point at that distance from the start, and which way the path goes there |
| `e:path_nearest(point)` | how far along the place nearest to a point is |
| `e:path_points()`, `e:path_point(i)` | how many points a Path has, and where one is (from 1) |
| `e:set_path_point(i, point)`, `e:add_path_point(point, smooth)` | moves one; adds one at the end |
| `e:path_width(i)`, `e:set_path_width(i, width)` | how wide the outline is there, times Outline: 1 as it is, 0 a tip |
| `e:remove_path_point(i)`, `e:clear_path()` | takes one or all of them out |

The first four work on every kind of shape, the others on a **Path**. What's drawn, an **Outline** collider and shadows follow a change by themselves. The rest is in the component: `e.Shape2D.rounding = 0.2`.

### Levels made by rules (TODO 6.7, D-380)

A plan is a grid of marks, one character each, with (0, 0) at the bottom left. `#` and the space are solid. Make one, then lay it onto a Tilemap:

```lua
levels.start("crypt", 48, 27, 7)                       -- a name, a size, and a seed: the same seed is the same level
levels.rooms("crypt", 9, 5, 9)                         -- up to 9 rooms of ".", 5 to 9 cells wide and high; corridors of ","
levels.replace("crypt", "#,#/?.?", "#+#/???")          -- a rule: doors where a corridor meets a room
levels.replace("crypt", ".", "$", 1, 8)                -- 8 coins
print("\n" .. levels.text("crypt"))                    -- to look at it

self:lay_tiles("crypt", "#", 0, 0, 0, "Walls")         -- tile 0 for every "#", from cell (0, 0), on the layer Walls
self:lay_terrain("crypt", ".", "Stone")                -- or a terrain, whose tiles fit each other
```

| Function | What it does |
|---|---|
| `levels.rooms(plan, most, smallest, largest, corridor, loops)` | rooms and the corridors that join them; `levels.room(plan, i)` gives `x`, `y`, `width` and `height` |
| `levels.caves(plan, open, smooth)`, `levels.connect(plan, mark, smallest)` | caves; joins the parts that no way goes between |
| `levels.noise(plan, mark, above, size, over)` | patches of a mark: water, grass, ore |
| `levels.replace(plan, find, put, chance, most, turn)` | a rule. Rows from the top with `/` between them; `?` is any mark, or stays as it is |
| `levels.write(plan, x, y, picture)`, `levels.text(plan)` | puts a room drawn by hand; the whole plan as text |
| `levels.get`, `levels.set`, `levels.count` | single cells, and how many have a mark |
| `levels.pick(plan, mark)`, `levels.farthest(plan, x, y, mark)` | a cell by chance; the one that's the longest walk away |
| `levels.random(plan)`, `levels.random_int(plan, a, b)` | chance that follows the plan's seed |
| `levels.noise_at(x, y, seed, size, detail)` | smooth noise from 0 to 1, without a plan |

Plans are there until the game stops. At most 64 of them, with up to 1048576 cells.

### Pathfinding (M3-G, D-189)

A* across a Tilemap, around the tiles of its collision layers (any Tilemap serves as the grid: give a top-down
level an invisible one).

* `path.find(map, from, to, diagonal?)` (C# `Pathfinding.Find`, C++ `path::find`): the middles of the cells from
  the one after `from`'s to `to`'s, as a list of points; `nil` (C# `null`, C++ empty) when there's no way.
  `diagonal` (on by default) also moves across corners, but never squeezes between two solid cells.
* `self:walk_to(map, to, speed, diagonal?)`: the object walks there itself at `speed` units a second, finding the
  way; a Rigidbody 2D walks by its velocity (it still bumps into things), anything else by its position. It ends
  exactly at `to`. False if there's no way. `self:walking()`, `self:stop_walking()`. A new walk replaces the last;
  walking stops while the game is paused.

```lua
function on_update(self, dt)
    if not self:walking() and input.mouse_pressed("left") then
        self:walk_to(scene.find("Level"), input.mouse_world(), 4)
    end
end
```

In 3D (D-264) the same functions take the object that has a **Navigation Mesh** (Add Component > Physics 3D):

* **Build** in the Inspector makes the mesh from the 3D colliders that don't move, for walkers of the size and the steepest slope and highest
  step you set. It's kept in a `.navmesh` file beside the scene, and the Scene view shows it while the object is selected. Build it again when
  the level changes. Without a file, the game makes it when it's first needed, which takes a moment.
* `path.find(map, from, to)`: the corners of the shortest way. Both points must be near the mesh: within a step or so to the side, and the walker's
  height up or down.
* `self:walk_to(map, to, speed)`: walks there, around walls and around others that walk. A Character Controller 3D or a Rigidbody 3D goes by its
  velocity, so gravity and steps work as usual; anything else by its position, at the height above the mesh it started from. It ends within
  the agent's Stop Distance of `to`, or beside whoever stands there.
* **Navigation Agent**, on the walker, sets its size, how fast it gets going, where it stops, and whether it avoids others and turns to where it's
  going. Up to 256 can walk on one mesh.

### Sprite animation (M3-G, D-190)

* **Clips** (`.anim`, Assets > New Animation Clip): frames of a sprite sheet (its grid, or `1 1` for the frames in the
  texture's import settings, and cells like `0-3 6`), a
  speed in frames a second, whether it loops, and **events** on frames (`2 step`).
* **Animators** (`.animator`, Assets > New Animator): **parameters** (float, int, bool or trigger), **states** (each
  plays a clip at a speed; one is the start) and **transitions** between them with conditions, all needed:
  `speed > 0.1`, `grounded`, `!grounded`, `jump` (a trigger: used up when the transition is taken), `end` (the
  clip has played through). From `Any` means from every state.
* **Aseprite files** (`.aseprite`, `.ase`, D-282) are textures: their frames, each with its visible layers flattened,
  side by side, with a pivot from a slice that has one (named `pivot`, or the first). A tag is a clip of its own:
  `state = Run 1 Art/hero.aseprite#run`, with the frames' own times and the tag's direction and repeats. Saving the
  file in Aseprite changes them in the running game.
* **Spine characters** (the JSON export with its `.atlas` and picture, D-378) are prefabs: drag the `.json` into the scene. Each animation is a clip,
  `state = Run 1 Art/hero.json#run`, and the file itself is an animator with a state for each, so `self:play_anim("run")` works at once. Its events
  call `on_animation_event`. `self.SpriteSkin.outfit = "winter, hat/red"` changes what it wears. Exporting again changes it in the running game.
* `once = Jump` in an animator (**Loop** off in the Animator panel) keeps a state at its clip's end, even if the clip loops.
* The **Animator 2D** component plays an animator on the object's Sprite Renderer during Play. Edit animators and
  clips in the **Animator** panel (Window > Animator): it shows the one selected in Assets, or the selected object's,
  with the frame preview; during Play it marks the state the selected object is in. Every edit is one undo step.
* Scripts: `self:set_anim_float(param, v)` (ints too), `self:set_anim_bool(param, b)`, `self:trigger_anim(param)`,
  `self:anim_float(param)`, `self:anim_bool(param)`, `self:anim_state()`, `self:play_anim(state)`,
  `self:anim_time()`. A clip's events call `on_animation_event(self, name)` on the object's scripts (C#
  `OnAnimationEvent(string)`, C++ `onAnimationEvent(std::string_view)`). Animators move on after `on_late_update`,
  so parameters set in `on_update` take effect the same frame.

```lua
function on_update(self, dt)
    self:set_anim_float("speed", math.abs(self.velocity.x))
    self:set_anim_bool("grounded", on_ground(self))
    if input.action_pressed("jump") then self:trigger_anim("jump") end
end

function on_animation_event(self, name)
    if name == "step" then audio.play("Audio/step.wav") end
end
```

**Bones that reach** (D-378), for an object with a Sprite Skin, on top of whatever plays, for one frame at a time:

```lua
self:reach_for("Hand", ladder.position, 1)            -- bends the arm; 1 is how much of it shows
self:look_toward("Head", input.mouse_world(), 1, 60)  -- turns by at most 60 degrees
local hand = self:joint_position("Hand")              -- where a bone starts, in the world
```

A foot that stays on its place, or a hand that holds an object, needs no script: add it to the Sprite Skin's **Reaches** in the Inspector.

### Game settings and localization (M3-G, D-191)

* **Display** (C# `Display`, C++ `display::`): `display.set_fullscreen(on)` (borderless, at the screen's
  resolution), `display.set_resolution(w, h)` (the window in points), `display.set_vsync(on)`,
  `display.set_frame_rate_cap(fps)` (0: none), and `fullscreen()`, `resolution()`, `vsync()`,
  `frame_rate_cap()` to read them. The player applies them after the frame; the editor's Play mode keeps its own
  window (and says so once). Save them in save data to remember them.
* **Strings by language:** one `.strings` file per language, named by its code, in `Localization/`
  (`Localization/en.strings`, `Localization/pt.strings`), with `key = string` lines (`\n` is a line break).
  Project Settings > General > Language picks the default language.
* `text.get(key)` (C# `Text.Get`, C++ `text::get`): the current language's string, else the default language's,
  else the key itself, so a missing translation shows instead of a blank. `text.has(key)`,
  `text.set_language(code)` (an error if there are no strings for it), `text.language()`,
  `text.language_count()` and `text.language_at(i)` for a settings menu's list.
* **Numbers as text (D-425):** `text.number(score)` is "3" for 3 and "2.5" for 2.5, rounded to 3 places or as many as
  you say (`text.number(seconds, 1)`), and `text.vector(v)` is "(1, 2.5, 0)". C# `Text.Number`, `Text.Vector`, C++
  `text::number`, `text::vector`: the same text in each language.
* A **UI Text** with a **Key** shows that key's string in the current language (its Text is what shows when it has
  none), and follows `text.set_language` at once. The editor shows the default language.
* `game.restart()` and the editor's Stop start again in the language the game started with: a game that remembers
  the player's choice saves it and calls `text.set_language` from its first script.

```lua
function on_start(self)
    text.set_language(save.get("language", text.language()))
    display.set_fullscreen(save.get("fullscreen", false))
end

function on_language_picked(code)
    text.set_language(code)
    save.set("language", code)
end
```

### Accessibility and captions (TODO 6.9, D-382)

Settings for the player that the engine applies to the whole game. Offer them in a settings menu and keep them in save data.

* `accessibility.set_text_scale(0.5 to 3)`: game UI text grows as far as its box lets it, so leave room. `set_ui_scale(0.5 to 3)`: the whole interface.
* `accessibility.set_color_filter(kind, amount)`: `"protanopia"`, `"deuteranopia"`, `"tritanopia"` or `"none"`; `amount` from 0 to 1. Moves differences they don't see into colors they do.
* `accessibility.set_reduce_motion(true)`: no camera shake, and interface animations only fade. Ask `reduce_motion()` before moving things about yourself.
* `captions.set_enabled(true)`: shows the **Caption** of each Audio Source that plays near enough to hear (a text, or a key of the language files), and
  `captions.show(text, seconds, speaker)`: 0 seconds is as long as it takes to read. `captions.set_background(0 to 1)`, `captions.clear()`.

```lua
function on_start(self)
    accessibility.set_text_scale(save.get("text_scale", 1))
    captions.set_enabled(save.get("captions", false))
    captions.show("Who's there?", 0, "Guard")
end
```

### Analytics (TODO 6.9, D-383)

What players do, sent to a server of yours, only when they agree. Set **Project Settings > Game > Analytics address** (https://).

* `analytics.should_ask()`: there's an address, and this player hasn't been asked. Ask, then `analytics.set_consent(yes)`. Offer the same choice in the settings: `consent()` is `"yes"`, `"no"` or `"unknown"`.
* `analytics.event(name, label, value)`: `analytics.event("level_done", "Cave", 42.5)`. Without consent it does nothing, so scripts needn't check. Never put in it what tells who someone is.
* The editor and playtests write events to the Console and send nothing. `ayana-player --project DIR --send-analytics` sends them, to try a server out (`http://localhost` is allowed too).

A POST of JSON arrives each 30 seconds or 50 events. Answer with any 2xx status; the game keeps events that can't be delivered and tries again:

```json
{"format": 1, "game": "Coin Hop", "system": "macOS", "player": "9f3c...", "events": [
  {"session": "c1a0...", "number": 4, "version": "1.0", "time": 1798412345, "at": 61.2, "name": "level_done", "label": "Cave", "value": 42.5}]}
```

`player` is a random number made when they agreed. `time` is in seconds since 1970, `at` since the game started. `label` and `value` are left out when they're empty and 0.
A batch can come twice when its answer got lost: `session` and `number` together name an event.

### Senses (TODO 7.3, D-410)

An object with **Senses** (Add Component > AI) notices those with the tag in **Looks For**: it sees who's in front of it and not behind a wall, hears
noises, and feels who hurts it. **Noticeable**, on the other, makes them harder to see. In 2D turn on **In 2D**, under More.

```lua
function on_update(self, dt)
    local who = senses.target(self)          -- noticed, and not forgotten yet; or nil
    if who then
        self:walk_to(scene.find("Ground"), senses.place(self), 4)
    elseif senses.how(self) == "heard" then  -- a noise: look there
        self:walk_to(scene.find("Ground"), senses.place(self), 2)
    end
end

-- on the player
senses.noise(self.position, 8, self)         -- a step on gravel, heard 8 away
self:get("Noticeable").visibility = 0.4      -- crouching
```

* `senses.sees(self, who?)`: right now. `senses.sure(self, who?)`: 0 to 1, for a mark over its head. At 1 it has noticed them.
* `senses.place(self)`, `senses.how(self)` (`"seen"`, `"heard"`, `"hurt"`), `senses.since(self)`: the newest thing it knows of.
* `senses.hurt(self, by?, from?)`: call it where damage is done. `senses.forget(self)`.
* The events `noticed` and `lost` come with the object that has the Senses.

Select the object to see how far and how wide it sees; while playing, a line goes to what it's aware of.

### Behavior trees (TODO 7.3 b, D-411)

A **Behavior Tree** (Add Component > AI) does what a `.behavior` file says: one step a line, and what belongs to a step further in.

```
value alarm = false          # scripts read and set these
value pace = 1.5

choose
    knows                    # Chase: for as long as its Senses know of someone
        walk_to target speed=4 near=1.2
        do catch_them wait=true
    clue                     # Look into a noise
        walk_to clue speed=2
        look_around 60 seconds=3
        forget
    patrol Posts speed=pace  # from one child of the object Posts to the next
```

`choose` does the first of its steps that can be done and looks from the top again each frame, so the chase takes over from the patrol. Everything
else that holds steps does them in order; when one fails, the rest isn't done. At the end it starts from the top again.

| Steps | |
|---|---|
| `choose`, `sequence`, `together ends=first`, `random` | which of the steps under it |
| `repeat 3`, `not`, `always`, `limit 5`, `cooldown 5` | how they end: again, the other way, done anyway, too late, not again so soon |
| `if ammo > 0`, `sees`, `knows`, `clue heard`, `near Door 2`, `chance 30` | checks: alone they're asked, and what's under them is done for as long as they're true |
| `wait 1 to=3`, `walk_to`, `patrol`, `look_at`, `look_around`, `play Wave`, `do shout`, `set alarm true`, `add ammo -1`, `emit alarm_rang`, `forget`, `log "here"` | actions |

A place is `target` (who its Senses noticed), `clue` (the newest thing they know of), `home` (where it began), `self`, one of the values,
`(1 0 2)`, or an object's name. `walk_to` and `patrol` walk on the scene's Navigation Mesh, or its Tilemap.
`patrol`'s points can be one of the values too, so that characters with the same file have rounds of their own: `ai.set(self, "round", scene.find("East Round"))`.

```lua
function on_start(self) ai.set(self, "pace", 2) end

function catch_them(self)                 -- "do catch_them wait=true"
    self:play_clip("Grab")
    timer.after(0.8, function() ai.finish(self) end)   -- ai.finish(self, false): it couldn't
end
```

`ai.get(self, name)`, `ai.set(self, name, value)`; `ai.step(self)` is the note of the step it's on, or what it is; `ai.stop(self)` and
`ai.restart(self)`. In C# they're `Ai.Get(...).AsNumber` and so on; the method a step calls is a public one, and in C++ it's registered with `AYANA_METHOD`.
A mistake in the file is an error in the Console with its line, and then the tree doesn't run.

### Mods (TODO 7.2 e, D-408)

What players add to the finished game, when **Project Settings > Game > Allow mods** is on. [MODS.md](MODS.md) says what a mod is and what it may hold.

* `mods.count()`, `mods.id(index)` from 1: every mod in the player's folder, used or not.
* `mods.name(id)`, `version(id)`, `description(id)`, `author(id)`: what it says of itself.
* `mods.enabled(id)`, `mods.set_enabled(id, on)`: switched on or off, from the next start of the game.
* `mods.used(id)`: in this run of the game. `mods.problem(id)`: why one that's on isn't, or `""`.
* `mods.folder()`: where players put them.

### Debug drawing (M3-G, D-186)

Shapes for seeing what code thinks: `draw.line(from, to, color?, seconds?)`, `draw.box(center, size, color?,
seconds?, angle?)`, `draw.circle(center, radius, color?, seconds?)`, `draw.text(at, text, color?, seconds?)`,
in 3D also `draw.cube(center, size, color?, seconds?, rotation?, on_top?)` and `draw.sphere(center, radius, color?,
seconds?, on_top?)`, `draw.clear()`, `draw.count()`. In a 3D scene, what's in front of a shape hides it, unless its
`on_top` (a line has one too) is true. C# `Draw.Line`, C++ `draw::line`. (`draw`, not `debug`: Lua has a `debug` library.)

* Positions are world points (x and y; 2D views). Colors are 0 to 1, white without one. Lines stay two screen
  points wide at any zoom; text is drawn at its point, facing the screen.
* `seconds` 0 (the default) draws for this frame: call it every frame from `on_update`. More keeps it that long, in
  real time, so it stays readable while the game is paused.
* They show in the editor's Game view and Scene view (2D) during Play, and in a development player. A release
  build of the player leaves them out (`draw.enabled()` is false and the calls do nothing) unless it's started
  with `--debug-draw`.

```lua
function on_fixed_update(self, dt)
    local hit = physics.raycast(self.position, self.position + vec(0, -1, 0), self)
    draw.line(self.position, self.position + vec(0, -1, 0), if hit then vec(0, 1, 0) else vec(1, 0, 0))
    draw.text(self.position + vec(0, 1, 0), `speed {math.floor(self.velocity.x)}`)
end
```

### The ground of a landscape

A **Terrain** (D-367) can be asked about its ground, by the object that has it:

* `ground:terrain_point(point)` is the place on it straight above or below a point, or `nil` beside it.
* `ground:terrain_layer(point)` is the name of the layer that's mostly painted there, such as `"Grass"`, or `""` beside it.

```lua
-- Steps that sound like what they're on.
local ground = scene.find("Valley")
local tone = { Grass = 0.75, Rock = 1.25, Snow = 0.55 }

function step(self)
    self.AudioSource.pitch = tone[ground:terrain_layer(self.position)] or 1
    self:play_sound()
end
```

`TerrainPoint` and `TerrainLayer` in C#. Rays and characters meet the ground when the object has a Collider 3D with the shape Terrain.

What grows on it is a **Foliage** (D-368), and its wind is a field like any other: `ground.Foliage.wind = vec(12, 0, 4)` for a storm, `ground.Foliage.gusts` for how much it comes and
goes. Plants bend away from characters and moving bodies by themselves. Changing `seed`, or a kind's density or size, grows all of them again, so don't do that every frame.

### The weather and the time of day

**Weather and Time** (D-369) is a component like any other: set what it should be, and it gets there by itself.

```lua
local sky = scene.find("Weather").Weather

sky.kind = "Storm"      -- Clear, Cloudy, Overcast, Fog, Rain, Storm or Snow; it takes changeTime seconds
sky.strength = 0.5      -- half of it
sky.hour = 21.5         -- half past nine in the evening
sky.dayLength = 20      -- a day takes 20 minutes; 0: time stands still

if sky.daylight < 0.3 then light_the_lamps() end        -- 0 at night, 1 by day
rain_sound.AudioSource.volume = sky.raining             -- also snowing, wetness and whiteness
if sky.flash > 0.5 then thunder_soon() end              -- lightning, for a moment
```

In C#: `sky.Kind = WeatherKind.Storm`, `sky.Daylight`. In C++: `sky->set_kind(5)`, `sky->daylight()`. It works in a 2D scene too (D-447).

## When something goes wrong (D-092, D-098)

* **A script error** is reported once with its file and line, and that script pauses (Lua: until its file
  changes; C#: until the scripts are rebuilt). The game carries on.
* **Values that aren't finite numbers** (NaN or infinity, usually from a division by zero) are refused by
  `position`, `local_position`, `rotation`, `rotation_3d`, `look_at`, `scale`, `velocity`, `apply_impulse`, the `physics` queries and
  `scene.spawn`, as a script error.
* **Colliders with no size** (scale 0, a zero or negative size or radius) and values that aren't numbers never
  stop the game: physics clamps or skips them and names the object in a warning.
* **Runaway spawning** stops with an error: more than 32 spawns inside one another (a spawned script that spawns
  from its start, and so on), or more than 1,000 spawns made by starting scripts in one frame.
* **C# `await`** continues on the game's thread, at the start of a following update, so the engine can be used
  after it, and an exception there (including in `async void`) is an ordinary script error. What's still waiting
  when Play stops or code reloads never runs. `Task.Delay` counts real time, so don't use it in headless
  playtests; use `await Wait.Seconds(s)` (game time, see [Waiting](#waiting-m3-g)).
* **Other threads** (`Task.Run`, `new Thread`) can compute, but can't call the engine: that raises an error. An
  unhandled exception on a thread you start yourself still ends the process.
* **Lua memory** is capped at 512 MB for all Lua scripts together. The script that needs more gets an "out of
  memory" error, is paused, and what it held is freed; the others carry on. Fixing its file starts it afresh.
  Values it left somewhere shared (`game.state`) stay. C# and C++ memory isn't capped.
* **A restart loop:** if `game.restart()` is called as the game starts (in `on_start`, or the first updates) more
  than 10 times in a row, it's ignored from then on and an error says so. Restarting after the game has played,
  as often as you like, is fine.
* **Repeated messages:** the same message again and again in a row is one Console row with a count, so a message
  printed every frame doesn't push the others out. In a headless report it's one entry with a `count`; `errors`
  and `warnings` still count each one. The terminal shows every line.
* **Constructors:** if a script's constructor or static constructor throws, the error points at that line and the
  object runs without the script.
* **What can't be caught:** an endless loop or endless recursion in C# freezes or ends the process, and so can a
  bad pointer in a C++ module. Lua's endless loops stop after 1 s. For these, the editor keeps a **recovery
  copy** (below).

### The recovery copy (D-093)

The editor keeps a copy of unsaved work in the project's `Library/Recovery`: as Play starts, before a C++ module
loads, and every minute while there are unsaved edits. If the editor crashes or has to be force quit, the next
time you open the project it offers to **Restore** it, **Discard** it, or ask again later (**Not Now**).
Restoring loads the work as unsaved changes: no file changes until you save. Saving, choosing "Don't Save" or
closing normally removes the copy. It holds the open scene (asset operations, prefabs and project settings are
written to disk as you make them). Preferences > General turns it off.

## Debugging (C# and C++)

* **Run > Attach Debugger (F5)** writes `.vscode/launch.json` in the project with the editor's process id and
  opens the project in your script editor. In VS Code, pick "Ayana: Attach C# (editor)" (needs the C#
  extension) or "Ayana: Attach C++ (editor)" (needs CodeLLDB on macOS and Linux) in Run and Debug. Rider and
  Visual Studio attach to the same process id, which is also copied to the clipboard.
* **Run > Wait for Debugger:** Play holds before `OnStart` until a debugger is attached, so breakpoints in
  `OnStart` are hit. Stop cancels; turning the option off starts the scripts without one.
* The player: `ayana-player --wait-for-debugger [--debugger-timeout S]`, then attach to the process id it logs.
* Ayana doesn't ship a debugger: use your IDE's (D-064).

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
follow something with a Camera Follow 2D, and parent HUD sprites to the camera so they move with it.

## Example: the Sandbox platformer

`samples/Sandbox/Assets/Scenes/Main.scene` with the scripts in `Assets/Scripts`:

| Script | On | Does |
|---|---|---|
| `player.lua` | Player | run / jump (ground check with two raycasts that skip itself and triggers), rides moving platforms, animation, stomp enemies from above, respawn when hurt or falling |
| `hud.lua` | HUD (child of the camera) | pins itself to the top-left with `game.view_size()`, shows `game.state.score` with sprite digits |
| `coin.lua` | each Coin (trigger) | bobs; +1 score, sound, destroy |
| `slime.lua` | each Slime (tag Enemy) | patrols around its start |
| `goal.lua` | Goal (trigger) | shows "CLEAR!", restarts after 3 s |

The camera has no script: a Camera Follow 2D follows the player inside the level, and a Parallax 2D moves the sky.
They share the score through `game.state`. The [C# version](../samples/PlatformerCS) keeps it in the HUD's
script, which the others find with `GetScript`. For a larger C# example, see
[Emberwood](samples/emberwood.md).

## Example: the physics demonstration

`samples/Sandbox/Assets/Scenes/Physics.scene` (open it from the Assets panel, or `ayana-player --scene
Scenes/Physics.scene`) walks through what 2D physics does, left to right:

| Station | Shows | Scripts |
|---|---|---|
| Coins at foot height under a plank | the ground check skips triggers, so running over coins never counts as standing; the plank is **One Way**: jump up through it, land on it | `player.lua`, `coin.lua` |
| A platform over a pit | a **Kinematic** body moved by `position` glides and carries the player, who adds its velocity | `mover.lua` (`offset`, `period`) |
| A blue zone with a tall ledge | `physics.set_gravity` while the player is inside a trigger: the ledge is only reachable in low gravity | `gravity_zone.lua` (`gravity`) |
| A fast ball and a thin moving wall | **Continuous**: at 40 units a second the ball bounces off the wall instead of passing through it between steps | `launcher.lua` (`speed`, `every`), `mover.lua` |

## Example: the effects demonstration

`samples/Sandbox/Assets/Scenes/Effects.scene` (`ayana-player --scene Scenes/Effects.scene`) is a night walk past
the 2D effects, left to right. The camera's ambient is a dim blue and Bloom is on, so lights and fire glow.

| Station | Shows | Scripts |
|---|---|---|
| A brazier | the **Fire** and **Smoke** presets, a warm Light 2D, then **Sparks**, **Magic** and **Dust** | |
| A lamp over two crates | **Shadows**: the crates (Shadow Caster 2D from their colliders), a box with its own shape moving through the light, the player's capsule, and a brick wall on a tile layer with **Casts Shadows** | `mover.lua` |
| A sign by the wall | the **Explosion** preset as a one-shot: it plays as the scene starts, then **E** plays it again | `burst.lua` (`key`) |
| A pond | **Water 2D** over water tiles reflects a lantern and its sparkles, with ripples, under **Rain** | |

The scene comes from `makeEffectsDemo()` in engine/scene/src/SampleScenes.cpp, built from the same presets as the
editor's **Create > Effects**.

# Creating scripts

* **Create > Script** (or the Hierarchy's "+") > Lua Script, C# Script or C++ Behaviour creates a script from a
  template and adds it to the selected object. The script is named after the object.
* The **Assets** menu and the Assets panel's right-click menu create one without attaching it.
* So does Inspector > **Add Component** > Lua / C# / C++ Script > New. A card whose script names nothing has a
  **New Script** button.
* The first C++ Behaviour also creates the project's module (`Source/CMakeLists.txt`). Everything is
  undoable, files included (D-052).

# C# scripts (M3)

When the editor is built with the .NET SDK (D-049), gameplay code can also be written in C#. A class deriving
from `Ayana.Behaviour` in any `.cs` file under `Assets/` is a script. Add it with Inspector > **Add
Component** > C# Script, or drop the `.cs` file on an object in the Hierarchy ([Scripts on
objects](#scripts-on-objects)).

```csharp
using Ayana;
using System.Numerics;

public class Spinner : Behaviour
{
    public float Speed = 90;              // a property: shown in the Inspector, overridable per object
    [Expose] int bonus = 1;               // private fields need [Expose]; [Hide] keeps a public one out

    public override void OnStart() => Engine.Print($"{Name} spins at {Speed}");

    public override void OnUpdate(float dt)
    {
        Entity.Rotation += Speed * dt;                 // the same API as Lua, in C# naming
        if (Input.Down("space")) Entity.Position += new Vector3(0, dt, 0);
        if (Entity.SpriteRenderer is SpriteRenderer s) s.Fps = 12;
    }

    public override void OnTriggerEnter(Entity other) => Engine.Print($"hit {other.Name}");
}
```

* **Callbacks:** the same lifecycle as Lua's: `OnEnable`, `OnStart`, `OnUpdate(float dt)`,
  `OnFixedUpdate(float step)`, `OnLateUpdate(float dt)`, `OnDisable`, `OnDestroy`, plus `OnTriggerEnter` /
  `OnTriggerExit`, `OnCollisionEnter` / `OnCollisionExit` and `OnSceneLoaded(string path)`. They run in the same
  [order](#scripts-on-objects) as every script's.
* **The full API reference** is [api/csharp.md](api/csharp.md), generated from the manifest (every class,
  property and method with its doc comment). In an IDE the same comments show on hover, from
  `Ayana.Engine.xml` next to the referenced `Ayana.Engine.dll`.
* **The API** is generated from the same manifest as Lua's (D-054):
  * `Entity` properties and methods (`Position`, `Rotation`, `Velocity`, `Play`, `Destroy`, …);
  * every component as a typed struct (`Entity.SpriteRenderer?.Fps`);
  * `Scene`, `Input`, `Physics`, `Game`, `Audio`, and `Engine` (`Print`, `Warn`, `Time`).

  An engine error throws a `ScriptException`.
* **Properties:** public fields of type `float`, `double`, `int`, `bool`, `string`, `Vector2` and
  `Vector3`. The Inspector shows them and stores only what an object changes. `[Range(0, 20)] public float Speed = 6;`
  shows a slider (an `int` moves in whole numbers; `[Range(0, 20, 0.5)]` sets the step).
* **Errors:** an exception is logged at its file and line (click it in the Console), and that script pauses.
  Compile errors appear in the Console and the status bar, and Play doesn't start until they're fixed.
* **Building:** the editor builds `Assets/**/*.cs` into `Library/ScriptAssemblies/Game.dll` when the
  project opens, when a `.cs` file changes, and before Play (Run > Compile C# Scripts forces it). For an IDE,
  use **Assets > Open C# Project**: it opens the project folder in VS Code (or your script editor from
  Preferences > External Tools; Rider and Visual Studio get the solution). Every build writes
  `Library/Game/Game.csproj` and a solution, `<project folder>.sln`, at the project root, so the C# extension
  loads the game code when the folder opens. Both are regenerated on every build, so don't edit them.
  * Saving a `.cs` file builds in the background; the editor keeps running. **While playing, the new code is
    hot-reloaded:**
    * every script keeps its fields and `{ get; set; }` properties by name (enums by name);
    * the scripts continue without `OnStart`;
    * a script that had paused on an exception runs again.

    **What starts over:** `static` fields, and `readonly` fields (they're set up as the new code says). So keep
    what changes during a game in ordinary fields or properties of a script, and don't mark `readonly` a list or
    array you fill in `OnStart`. A script that others need can be [found](#scripts-finding-each-other) and kept
    in a field; that reference is carried. Both C# samples are written this way.

    The status bar shows "C# scripts reloaded · N ms". If the new code doesn't compile, the game keeps
    running the last good build and the errors are in the Console.
  * `ayana-player` runs `Game.dll` as built. `--build-scripts` rebuilds it first when the .NET SDK is
    installed.
  * **NativeAOT:** `ayana-player --csharp aot --build-scripts` compiles the game code ahead of time into
    one native library (`Library/Native/<rid>/libAyanaGame.dylib|.so`). It contains the .NET runtime, so the
    player then runs C# without any .NET installed. `--csharp auto`, the default, uses that library when it
    is up to date, else the hosted runtime.
  * Under NativeAOT there's no hot reload, and exceptions report the script's class rather than a file and
    line. Verified on macOS and Linux; Windows and consoles come with packaging (M5).

# The project manifest

The editor writes `Library/ayana-manifest.json` whenever the C# game code or the C++ module loads or
hot-reloads: the engine's reflection manifest (types, components, the script API with doc comments) plus the
game code's script classes and their properties, by language (D-053, readiness item a). Tools read it; it's a
per-machine cache, like the rest of `Library/`.

# C++ gameplay modules (M3)

A project can also have gameplay code in C++: a `Source/` folder with a `CMakeLists.txt`, built into one shared
library the editor and the player load. Behaviours derive from `ayana::module::Behaviour`, are registered with
`AYANA_BEHAVIOUR`, and are added with Inspector > **Add Component** > C++ Script.

```cmake
# Source/CMakeLists.txt
cmake_minimum_required(VERSION 3.28)
project(Game CXX)
find_package(AyanaModule REQUIRED)   # the editor points it at its SDK
ayana_add_module(Game)                # every .cpp / .h under Source/
```

```cpp
// Source/Spinner.cpp
#include <ayana/module/Module.h>
using namespace ayana::module;

struct Spinner : Behaviour {
    float speed = 90.0f;                 // properties: float, double, int, bool, std::string, Vec3
    std::string label = "spin";
    void onStart() override { engine::print("Spinner on " + entity.name()); }
    void onUpdate(float dt) override { entity.set_rotation(entity.rotation() + speed * dt); }
    void onTriggerEnter(Entity other) override { engine::print("hit " + other.name()); }
};
AYANA_BEHAVIOUR(Spinner, AYANA_PROPERTY(Spinner, speed), AYANA_PROPERTY(Spinner, label));
```

* **Sliders:** `AYANA_PROPERTY_RANGE(Spinner, speed, 0, 360)` instead of `AYANA_PROPERTY` shows a slider.
* **Callbacks:** `onEnable`, `onStart`, `onUpdate`, `onFixedUpdate`, `onLateUpdate`, `onDisable`, `onDestroy`,
  and the trigger and collision ones, as in [Lifecycle](#lifecycle).
* **The API** is generated from the same manifest as Lua's and C#'s:
  * `Entity` methods (`position()` / `set_position()`, `play()`, `destroy()`, …);
  * components (`entity.getSpriteRenderer()->set_fps(12)`);
  * `scene::`, `input::`, `physics::`, `game::`, `audio::`, and `engine::` (`print`, `warn`, `time`).

  A module links no engine library: it talks to the engine only through the C ABI table it gets when it
  loads.
* **Vectors:** `#include <ayana/module/Vectors.h>` for `a + b`, `v * 2`, `distance(a, b)`, `length(v)`, `dot(a, b)`,
  `unit(v)` (the same way, one unit long) and `toward(a, b, step)`. Leave it out if your module has such operators
  of its own.
* **Errors:** an engine error inside a callback (a missing component, a destroyed object), or any C++
  exception, is reported in the Console and pauses that script. A crash (a bad pointer) still takes the
  process down.
* **Building:** the editor builds `Source/` when the project opens, in the background when a file there
  changes, and before Play (Run > Build C++ Module forces it).
  * It needs CMake and a C++ compiler; the editor uses the ones it was built with.
  * Compile errors are located in the Console, and Play waits until they're fixed.
  * Opening a project compiles it in the background, and Play waits for that (D-435); C# does the same.
  * **Hot reload:** a build that finishes while playing replaces the running module.
    * Every script keeps its registered fields: `AYANA_PROPERTY`, plus `AYANA_STATE(Type, field)` for state
      the Inspector shouldn't show.
    * Scripts continue without `onStart`; other members start from their initializers, and statics start
      over.
    * A class that's gone is dropped with a warning.
    * If the new build doesn't compile or load, the game keeps running the old one.
  * `ayana-player` loads `Library/Modules/<lib>Game<ext>`, and `--build-scripts` builds it first.
