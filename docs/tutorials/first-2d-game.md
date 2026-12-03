# Your first game: a 2D platformer from scratch

This tutorial builds a complete little platformer in Ayana, starting from an empty project. You'll paint a
level, make a hero who runs and jumps, add coins, an enemy, a score on screen, a goal, sound and lighting, and
then play the game outside the editor.

It takes about an hour. You don't need to know Ayana, and you don't need to have written Lua before; every script
is given in full and explained. The finished game is small, but it uses the same parts as a large one: sprites,
tilemaps, physics, scripts, prefabs, UI and audio.

**What you'll build:** a hero who runs with A / D or the arrow keys and jumps with Space. Coins add to the score,
landing on a slime squashes it, touching one from the side or falling into a pit starts the level again, and
reaching the flag wins.

## Contents

1. [Before you start](#1-before-you-start)
2. [Create the project](#2-create-the-project)
3. [Bring in your art](#3-bring-in-your-art)
4. [Paint the level](#4-paint-the-level)
5. [Add the hero](#5-add-the-hero)
6. [Make the hero move](#6-make-the-hero-move)
7. [A camera that follows](#7-a-camera-that-follows)
8. [Coins, and prefabs](#8-coins-and-prefabs)
9. [The score on screen](#9-the-score-on-screen)
10. [An enemy](#10-an-enemy)
11. [Winning and losing](#11-winning-and-losing)
12. [Sound and music](#12-sound-and-music)
13. [Lights, glow and particles](#13-lights-glow-and-particles)
14. [Play it outside the editor](#14-play-it-outside-the-editor)
15. [Where to go next](#15-where-to-go-next)

## 1. Before you start

You need the Ayana editor. Start it, and it opens the **Project Hub**.

You also need some art and sounds. Any PNG images and WAV, FLAC or MP3 sounds work. This tutorial assumes 16 × 16
pixel art:

| File | What it is |
|---|---|
| `tileset.png` | Your level's tiles in a grid, each **16 × 16** pixels (tilesets use 16-pixel tiles), for example 128 × 64: 8 columns, 4 rows |
| `player.png` | The hero's animation frames side by side in one row, each 16 × 16. Frame 0 standing, frames 1–4 running, frame 5 jumping (96 × 16) |
| `coin.png` | A coin's frames in one row (for example 4 frames, 64 × 16) |
| `slime.png` | An enemy's frames in one row (for example 2 frames, 32 × 16) |
| `flag.png` | The goal: any small image |
| `jump.wav`, `coin.wav`, `hit.wav`, `music.wav` | Sounds (optional) |

If you don't have art yet, the **2D Platformer** template that ships with Ayana has art in exactly this layout
(`Textures/` and `Audio/` in its project folder): create one from the Hub and copy the files from there. Any other
art works too; if your sprite frames are a different size or count, change the numbers where this tutorial uses
them.

A few words used throughout:

* **Scene:** a level or screen. It holds **objects**.
* **Object:** anything in a scene: the hero, a coin, the camera. Each object is made of **components**.
* **Component:** one ability of an object: a Sprite Renderer draws an image, a Rigidbody 2D makes it move with
  physics, a Collider 2D gives it a shape.
* **Script:** code you attach to an object to give it behaviour.
* **World unit:** the scene's unit of distance. With 16-pixel art, one tile is one unit.

## 2. Create the project

1. In the Project Hub, click **New Project**.
2. Under **Template**, choose **Empty Project**, and next to **Start with**, choose **2D**.
3. Type a **Name**, such as `Coin Hop`, and pick a **Location** (Browse...). Click **Create**.

The editor opens your new project. It's empty except for a **Main Camera**, already set up for 2D, in the scene
`Scenes/Main.scene`. On disk, the project folder holds:

```
Coin Hop/
  project.ayana        the project's settings
  Assets/              everything the game uses
    Scenes/  Textures/  Scripts/  Audio/  Prefabs/  Fonts/
  Library/             the editor's cache (you can ignore it)
```

**The editor at a glance:**

* **Hierarchy** (left): the objects in the scene. Drag to put one inside another; double-click to rename.
* **Scene view** (middle): your level. Right-drag or middle-drag pans, the mouse wheel zooms, **F** frames the
  selected object.
* **Inspector** (right): the selected object's components. Change any value here.
* **Assets** (bottom): your project's files. Drag them into the scene.
* **Console** (bottom): messages, errors and `print` output. You can also type Lua here.
* **Top bar:** **Play** (⌘P on macOS, Ctrl+P elsewhere) runs the game in the editor. Press it again to stop;
  anything that changed while playing goes back to how it was.

Switch to the 2D layout for this tutorial: **View > Layout > 2D**. It adds the **Tile Palette** you'll paint
with. Press **⌘S** (Ctrl+S) often; everything you do can also be undone with **⌘Z** (Ctrl+Z).

## 3. Bring in your art

1. In the **Assets** panel, open the `Textures` folder.
2. Click **Import** (top right of the panel) and pick your PNG files. They're copied into `Assets/Textures`.
3. Open the `Audio` folder and import your sounds the same way.

Files you copy into the `Assets` folder outside the editor (with Finder or Explorer) appear too, and when you
change one in a paint program the game picks up the new version, even while it's playing.

## 4. Paint the level

1. Choose **Create > 2D Object > Tilemap**. A **Tilemap** object appears in the Hierarchy, already selected.
2. In the Inspector, set **Tileset** to `Textures/tileset.png` (click the field and pick it, or drag the file onto
   it from Assets). **Grid** shows how many tiles the image holds, such as "8 × 4 tiles". (A file named
   `tileset.png` is picked for you when the tilemap is created.)
3. The tilemap has one layer, **Ground**, with **Collision** ticked. That makes everything painted on it solid:
   the hero will stand on it and bump into it.
4. In the **Tile Palette**, click a ground tile.
5. In the Scene view, paint with the tools on the left edge of the view:

| Tool | Use |
|---|---|
| Brush | Click or drag to paint single tiles. Hold **Alt** and click to pick up a tile from the level |
| Rectangle | Drag to fill a rectangle: the quickest way to lay ground |
| Bucket fill | Fill an enclosed area |
| Eraser | Remove tiles |

Paint a floor about 40 tiles long near the bottom of the view, a few raised platforms to jump on, and leave a
gap or two in the floor as pits. Keep the start of the floor around the scene's centre (where the Scene view
starts), since the hero will start there.

**Decoration that isn't solid:** in the Tilemap's Inspector, click **+ Layer** under **Layers**. With the new layer
selected in the list, set its **Layer Name** to `Decor`, leave **Collision** off and give it an **Order** below
the Ground layer's to draw it behind. You always paint into the layer selected in the list (the Hierarchy lists
them under the tilemap too). Paint grass, signs or background rocks.

Press **Play** to look at your level through the camera, and Play again to stop.

## 5. Add the hero

1. Drag `player.png` from Assets into the Scene view, onto the floor near the start. A sprite appears where you
   drop it.
2. With it selected, at the top of the Inspector, rename it `Player`. Set its **Tag** to `Player` (pick it from
   the Tag list); scripts will use the tag to find it.
3. In its **Sprite Renderer**:
   * **Columns** `6`, **Rows** `1`: the image is a strip of 6 frames. Now only the first frame shows.
   * **Pixels/Unit** `16`: 16 pixels of art make one world unit, so the hero is one tile tall.
   * **Order** `10`: draw it in front of the level.
4. Click **Add Component** > **Rigidbody 2D**. Leave **Body Type** on **Dynamic** (moved by physics and gravity)
   and **Fixed Rotation** ticked (so it doesn't tip over).
5. **Add Component** > **Collider 2D**:
   * **Shape** `Capsule`, **Size** `0.5, 0.9`: a rounded shape a little narrower than the art slides along
     walls and over tile edges without catching.
   * **Friction** `0`: the script controls the hero's speed, so friction would only make it stick to walls.

Press **Play**. The hero drops onto the floor and stands there. Physics is working; now it needs a script.

## 6. Make the hero move

Scripts are Lua files in `Assets/Scripts`. Ayana runs them with [Luau](https://luau.org), a fast, safe Lua.

1. In Assets, open `Scripts`, right-click an empty spot and choose **New Lua Script**. Rename the new file
   (right-click > Rename) to `player.lua`.
2. Drag `player.lua` onto **Player** in the Hierarchy. It appears as a card at the bottom of the Player's
   Inspector.
3. Double-click `player.lua` to open it in your code editor (choose which one in **Preferences > External
   Tools**), and replace its contents with:

```lua
-- player.lua: run, jump, animate.

-- Tunable values: they appear on the script's card in the Inspector.
properties = {
    speed = 6.0,
    jump_speed = 15.0,
}

-- Frames in player.png: 0 standing, 1-4 running, 5 jumping.
local IDLE, RUN, JUMP = 0, 1, 5

-- True when there's something solid just below the hero's feet.
local function on_ground(self)
    local p = self.position
    for _, dx in { -0.2, 0.2 } do -- one ray near each edge of the feet
        local hit = physics.raycast(p + vec(dx, -0.35, 0), p + vec(dx, -0.6, 0))
        if hit and hit.entity ~= self then
            return true
        end
    end
    return false
end

function on_update(self, dt)
    local move = input.axis("horizontal") -- -1 (left) to 1 (right): A/D, arrows or a gamepad stick
    local grounded = on_ground(self)

    local vy = self.velocity.y
    if grounded and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then
        vy = properties.jump_speed
    end
    self.velocity = vec(move * properties.speed, vy, 0)

    -- Face the way we're going.
    if move < -0.1 then self.flip_x = true elseif move > 0.1 then self.flip_x = false end

    -- Pick an animation: play(first frame, frame count, frames per second).
    if not grounded then
        self:play(JUMP, 1, 0)
    elseif math.abs(move) > 0.1 then
        self:play(RUN, 4, 10)
    else
        self:play(IDLE, 1, 0)
    end
end
```

Save, and press **Play**. Run with A / D or the arrows and jump with Space.

**How it works:**

* `on_update(self, dt)` runs every frame. `self` is the object the script is on; `dt` is the time since the last
  frame, in seconds.
* `self.velocity` is the hero's speed in units per second. Setting its x makes the hero run; setting its y once
  makes it jump, and gravity brings it down again.
* `physics.raycast(from, to)` returns what a line between two points hits, or `nil`. Two short lines under the
  feet tell us whether the hero is standing on something, so it can't jump in mid-air.
* `vec(x, y, z)` makes a position or direction.

**Try changing it while the game runs.** Change `jump_speed` to `20` and save while playing: the script reloads
straight away and the hero jumps higher. Or change **Jump Speed** on the script's card in the Inspector. Values
changed in the Inspector during Play go back when you stop; the card's ⋮ menu has **Keep Values After Play** to
keep them.

If something's wrong in the script, the **Console** shows the error with its line number. Click it to open the
script at that line; fix it, save, and the script carries on.

## 7. A camera that follows

The camera stays still, so the hero can run off screen. Give the camera a script:

1. Create `Scripts/camera.lua` as before and drag it onto **Main Camera**.
2. Replace its contents with:

```lua
-- camera.lua: follows the player smoothly.

local target

function on_start(self)
    target = scene.find_tag("Player") -- the object tagged "Player"
end

-- on_late_update runs after everything has moved this frame, so the camera never lags a frame behind.
function on_late_update(self, dt)
    if not target then return end
    local p, t = self.position, target.position
    local x = p.x + (t.x - p.x) * math.min(1, dt * 6)         -- close in on the hero quickly sideways
    local y = p.y + (t.y + 1.5 - p.y) * math.min(1, dt * 3)   -- and a bit more gently up and down
    self.position = vec(x, y, p.z)
end
```

`on_start` runs once, before the first update. Moving part of the way to the target each frame gives a smooth
follow.

**How much the camera shows:** select Main Camera and change its Camera component's **View Height**, the number
of world units it shows from top to bottom (11 by default). Smaller zooms in. **Pixel Perfect** keeps the pixel
art crisp at any window size.

## 8. Coins, and prefabs

1. Drag `coin.png` into the scene above a platform. Name it `Coin` and set its tag to `Collectible`.
2. **Sprite Renderer:** **Columns** `4`, **Frame Count** `4`, **FPS** `8`. It now spins on its own, without any
   script.
3. **Add Component > Collider 2D:** **Shape** `Circle`, **Radius** `0.4`, and tick **Is Trigger**. A trigger
   doesn't block anything; it only reports when something overlaps it. There's no Rigidbody: the coin stays put.
4. Create `Scripts/coin.lua`, drag it onto the coin, and write:

```lua
-- coin.lua: collected when the player touches it.

function on_trigger_enter(self, other)
    if other and other.tag == "Player" then
        game.state.score = (game.state.score or 0) + 1
        self:destroy()
    end
end
```

`on_trigger_enter` runs when another object starts overlapping this trigger. `game.state` is a table every script
shares, the place for things like the score.

**Now make it reusable.** You want many coins, and if you change one later, all of them should change. That's
what a **prefab** is for:

1. Right-click **Coin** in the Hierarchy > **Create Prefab**. It's saved as `Prefabs/Coin.prefab`, and the coin in
   the scene becomes an instance of it.
2. Drag `Coin.prefab` from Assets into the scene as many times as you like, or select a coin and press **⌘D**
   (Ctrl+D) to duplicate it, then move it. Place coins along the level.
3. To change all coins: double-click `Coin.prefab` to open it, change it, save. Or change one instance and click
   **Apply** at the top of its Inspector. Fields changed on just one instance are marked with an accent bar; that
   instance keeps them.

## 9. The score on screen

Game UI is made of ordinary objects too.

1. **Create > UI > Text.** This makes a **Canvas** (the root of a screen UI) with a **Text** element inside it.
2. Rename the text `Score`. In its Inspector:
   * **Text:** `Coins: 0`.
   * **Anchor:** pick **Top Left** from the anchor presets while holding **Alt**, which also moves it there. It
     now stays in the top-left corner on any screen size.
   * Pick a size and a color you like.
3. In `coin.lua`, show the new score after adding to it:

```lua
function on_trigger_enter(self, other)
    if other and other.tag == "Player" then
        game.state.score = (game.state.score or 0) + 1
        ui.set_text("Score", "Coins: " .. game.state.score)
        self:destroy()
    end
end
```

`ui.set_text(name, text)` finds the UI element with that name and sets its text (`..` joins strings in Lua).

To lay out UI visually, open the **UI Designer** tab (next to Game): drag elements on the canvas, resize them with
the handles and see the layout at different screen sizes. Everything about game UI, from buttons and menus to
health bars and gamepad navigation, is in [UI.md](../UI.md).

## 10. An enemy

1. Drag `slime.png` onto a platform with room to walk. Name it `Slime`, tag `Enemy`.
2. **Sprite Renderer:** **Columns** `2`, **Frame Count** `2`, **FPS** `3`, **Order** `5`.
3. **Add Component > Rigidbody 2D** (Dynamic, so it falls and stands on the ground), and **Collider 2D** with
   **Shape** `Box`, **Size** `0.8, 0.55`.
4. Create `Scripts/slime.lua`, drag it on, and write:

```lua
-- slime.lua: walks back and forth around where it starts.

properties = {
    speed = 1.5,
    range = 2.0, -- how far it walks each way
}

local start_x
local dir = -1

function on_start(self)
    start_x = self.position.x
end

function on_update(self, dt)
    local x = self.position.x
    if x < start_x - properties.range then dir = 1 elseif x > start_x + properties.range then dir = -1 end
    self.velocity = vec(dir * properties.speed, self.velocity.y, 0)
    self.flip_x = dir < 0
end
```

5. Make it a prefab (**Create Prefab**) and place a few. Each one can have its own **Speed** and **Range** on its
   script card.

Now teach the hero about slimes. Add this to the end of `player.lua`:

```lua
-- Two solid objects touched.
function on_collision_enter(self, other)
    if not other or other.tag ~= "Enemy" then return end
    if self.position.y > other.position.y + 0.35 then
        other:destroy()                                           -- landed on top: squash it
        self.velocity = vec(self.velocity.x, 8, 0)                -- and bounce
    else
        game.restart()                                            -- hit from the side: start again
    end
end
```

`game.restart()` starts the level again, as it was when Play began: the coins come back and `game.state` starts
empty, so the score goes back to 0.

## 11. Winning and losing

**Falling into a pit.** In `player.lua`, add to the end of `on_update`:

```lua
    if self.position.y < -10 then -- fell below the level
        game.restart()
    end
```

(Put it before the function's final `end`. Use a number a few units below your lowest floor.)

**The goal.**

1. Add a win message: **Create > UI > Text** again, name it `You Win`, give it the text `You win!`, make it big,
   and anchor it to the **Center** (hold Alt). Then untick the checkbox beside its name at the top of the
   Inspector to make it inactive: hidden until the game shows it.

   To keep editing a hidden element, click the **eye** on its row in the UI Designer's **UI Elements** panel. That
   shows it in the designer only; the game still starts with it hidden.

2. Drag `flag.png` to the end of the level. Name it `Goal`. **Add Component > Collider 2D**, tick **Is Trigger**.
3. Create `Scripts/goal.lua`, drag it onto the flag:

```lua
-- goal.lua: the player reached the flag.

local won_at -- when the player arrived, or nil

function on_trigger_enter(self, other)
    if other and other.tag == "Player" and not won_at then
        won_at = time()
        ui.show("You Win")
    end
end

function on_update(self, dt)
    if won_at and time() - won_at > 3 then -- three seconds later, play again
        game.restart()
    end
end
```

`time()` is the number of seconds since the game started; `ui.show` makes a hidden UI element visible.

You now have a complete game: run, jump, collect, squash, win. Press Play and try it from start to finish.

## 12. Sound and music

**Sound effects** are one line each. In `player.lua`, where the jump happens:

```lua
    if grounded and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then
        vy = properties.jump_speed
        audio.play("Audio/jump.wav", 0.6) -- the file, and a volume from 0 to 1
    end
```

Add `audio.play("Audio/coin.wav")` in `coin.lua` before `self:destroy()`, and `audio.play("Audio/hit.wav")` where
the hero squashes a slime.

**Music:**

1. **Create > Audio Source.** Name it `Music`.
2. In its Inspector, set **Clip** to `Audio/music.wav`, tick **Loop**, keep **Play On Start** ticked, and lower
   the **Volume** to about `0.4`.

It starts when the game starts and loops until it ends.

## 13. Lights, glow and particles

Optional, but this is where a small game starts to look good.

**Night and lights.**

1. Select **Main Camera**. Set its **Ambient Color** to a dark blue: that's the light everywhere. White means
   unlit, as it was until now.
2. **Create > Light > 2D Light.** Drag it onto **Player** in the Hierarchy so it becomes a child and moves with
   the hero, and set its **Position** to `0, 0, 0` so it sits on the hero. In its Inspector, set **Radius** to
   about `5`. The hero now carries a warm light through the dark.
3. On the Coin prefab's Sprite Renderer, set **Emissive** to `1`: coins glow in the dark. To make them bloom, set
   the camera's **Bloom Strength** to `0.6` and a coin's **Brightness** above 1.

**A burst of sparkles when a coin is collected.**

1. **Create > Particle Emitter 2D.** Name it `Sparkles`. In its Inspector, set **Rate** to `0` (it only emits when
   told to), **Space** to `World` (particles stay where they appear) and pick a **Speed**, **Lifetime**, **Start
   Color** and **End Color** you like.
2. In `coin.lua`, before `self:destroy()`:

```lua
        local sparkles = scene.find("Sparkles")
        if sparkles then
            sparkles.position = self.position
            sparkles:emit(12)
        end
```

## 14. Play it outside the editor

Save the scene (**⌘S**). The game starts at its project's start scene, `Scenes/Main.scene` here; you can change it
in **File > Project Settings**.

To play the game on its own, without the editor, run the Ayana player with your project folder:

```sh
ayana-player --project "path/to/Coin Hop"
```

The player is in the same folder as the editor (`build/<preset>/bin` when you build Ayana from source).

**Test it automatically.** The player can also play the game with no window, holding keys at set times and
reporting what happened, which is handy for checking a level still works after a change:

```sh
ayana-player --project "path/to/Coin Hop" --headless --max-seconds 5 \
    --hold d@0.5-3 --hold space@1.2-1.3 --watch Player.position --watch '=game.state.score' --report json
```

It prints a report (JSON) with the hero's final position, the score, and every message and error. The run is the
same every time.

## 15. Where to go next

* **Polish the hero:** add a short "coyote time" (jumping is still allowed a moment after leaving a ledge), a
  variable jump height (cut `velocity.y` when Space is released early) and a hurt flash using the Sprite
  Renderer's `color`.
* **Menus:** a title screen and a pause menu with buttons. Buttons call a function in your scripts when clicked;
  see [Events: calling your scripts](../UI.md#events-calling-your-scripts).
* **More levels:** add scenes with **File > New Scene**. Keep the hero and HUD as prefabs so every level shares
  them.
* **The full scripting reference:** [SCRIPTING.md](../SCRIPTING.md). Everything in the Inspector can be changed
  from a script (`self.SpriteRenderer.fps = 12`).
* **Write gameplay in C# or C++** instead of Lua, or mix them; see [SCRIPTING.md](../SCRIPTING.md). The **Top-Down
  RPG** template (Emberwood) is a larger game written in C#.
* **Look at the templates:** the **2D Platformer** template is a finished version of this kind of game, with a
  level, a HUD drawn with sprites and a camera that stays inside the level.
