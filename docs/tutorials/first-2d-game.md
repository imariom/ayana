# Your first game: a 2D platformer from scratch

This tutorial builds a complete little platformer in Ayana, starting from an empty project. You'll paint a
level, make a hero who runs and jumps, add coins, an enemy, a score on screen, a goal, sound and lighting, and
then play the game outside the editor.

It takes about an hour. The gameplay code is in C#. You don't need to know Ayana, and a little C# (or Java, or
any language with classes) is enough; every script is given in full and explained. The finished game is small, but it uses the same parts as a large one: sprites,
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

C# scripts also need the **.NET SDK** (the version in Ayana's [global.json](../../global.json), currently 11.0.100),
which compiles them. The README's [build section](../../README.md) shows how to install it. You'll also want a
code editor: VS Code with Microsoft's C# extension works well, and so do Rider and Visual Studio.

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
* **Script:** code you attach to an object to give it behaviour: here, a C# class.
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
* **Console** (bottom): messages, errors and `Engine.Print` output. Click an error to open its script at that line.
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

   The capsule's outline appears over the hero in the Scene view. To fit it by hand instead of typing numbers,
   pick **Edit Shape** (the shield, last on the tool strip) and drag its edges or its middle.

Press **Play**. The hero drops onto the floor and stands there. Physics is working; now it needs a script.

## 6. Make the hero move

Scripts are C# classes in `.cs` files under `Assets/`. The editor compiles them for you whenever you save one.

1. Select **Player** in the Hierarchy and choose **Create > Script > C# Script**. This creates
   `Scripts/Player.cs`, with a class named `Player` (after the object), and adds it to the Player: it appears as a
   card at the bottom of the Inspector.
2. Choose **Assets > Open C# Project**. Your project opens in your code editor (VS Code by default; choose
   another in **Preferences > External Tools**), with completion and documentation for the whole Ayana API. In
   VS Code, install Microsoft's C# extension when it offers. (To open one script, use the **⋮** menu on its card
   in the Inspector > **Open Script**.)
3. Replace the contents of `Player.cs` with:

```csharp
using Ayana;
using System;
using System.Numerics;

/// <summary>The hero: runs, jumps and animates.</summary>
public class Player : Behaviour
{
    // Tunable values: public fields appear on the script's card in the Inspector.
    public float Speed = 6f;
    public float JumpSpeed = 15f;

    // Frames in player.png: 0 standing, 1-4 running, 5 jumping.
    const int Idle = 0, Run = 1, Jump = 5;

    // True when there's something solid just below the hero's feet.
    bool OnGround()
    {
        Vector3 p = Position;
        foreach (float dx in new[] { -0.2f, 0.2f }) // one ray near each edge of the feet; skip our own body
            if (Physics.Raycast(p + new Vector3(dx, -0.35f, 0), p + new Vector3(dx, -0.6f, 0), Entity) is not null)
                return true;
        return false;
    }

    public override void OnUpdate(float dt)
    {
        float move = Input.Axis("horizontal"); // -1 (left) to 1 (right): A/D, arrows or a gamepad stick
        bool grounded = OnGround();

        float vy = Entity.Velocity.Y;
        if (grounded && (Input.Pressed("space") || Input.Pressed("w") || Input.Pressed("up")))
            vy = JumpSpeed;
        Entity.Velocity = new Vector3(move * Speed, vy, 0);

        // Face the way we're going.
        if (move < -0.1f) Entity.FlipX = true;
        else if (move > 0.1f) Entity.FlipX = false;

        // Pick an animation: Play(first frame, frame count, frames per second).
        if (!grounded) Entity.Play(Jump, 1, 0);
        else if (Math.Abs(move) > 0.1f) Entity.Play(Run, 4, 10);
        else Entity.Play(Idle, 1, 0);
    }
}
```

Save, and press **Play**. Run with A / D or the arrows and jump with Space.

**How it works:**

* A script is a class that derives from `Behaviour`. You override the methods you need, and the engine calls
  them.
* `OnUpdate(float dt)` runs every frame. `dt` is the time since the last frame, in seconds.
* `Entity` is the object the script is on. `Position` is a shortcut for `Entity.Position`.
* `Entity.Velocity` is the hero's speed in units per second. Setting its X makes the hero run; setting its Y once
  makes it jump, and gravity brings it down again.
* `Physics.Raycast(from, to, Entity)` returns what a line between two points hits, or `null`, skipping the hero's
  own body (`Entity`) and triggers such as coins. Two short lines under the feet tell us whether the hero is
  standing on something solid, so it can't jump in mid-air.
* `Vector3` (from `System.Numerics`) is a position or direction.

**Tune it in the Inspector.** The public fields `Speed` and `JumpSpeed` appear on the script's card as **Speed**
and **Jump Speed**. Change them, even while the game runs, to find what feels right. Values changed during Play
go back when you stop; the card's ⋮ menu has **Keep Values After Play** to keep them.

**Change the code while the game runs.** Change the running animation's speed from `10` to `16` in
`Entity.Play(Run, 4, 10)` and save while playing. The editor recompiles in the background, the status bar shows
"C# scripts reloaded", and the hero runs with the new code straight away. A reload keeps every script's fields as
they were, so the game carries on where it was. (That's also why changing `JumpSpeed = 15f` in the code doesn't
change a game that's already running: the field keeps its value. Use the Inspector for that.)

**When something's wrong:**

* A **compile error** (a typo, a missing `;`) appears in the **Console** with its file and line, and in the
  status bar. Click it to open the script at that line. Play doesn't start until it's fixed; if the game is
  already running, it keeps the last code that compiled.
* An **exception** while playing is logged at its file and line too, and that script pauses. Fix it and save; the
  script runs again.

## 7. A camera that follows

The camera stays still, so the hero can run off screen. Give the camera a script:

1. Select **Main Camera** and choose **Create > Script > C# Script**. It creates `Scripts/MainCamera.cs`.
2. Replace its contents with:

```csharp
using Ayana;
using System;
using System.Numerics;

/// <summary>Follows the player smoothly.</summary>
public class MainCamera : Behaviour
{
    Entity? target;

    public override void OnStart()
    {
        target = Scene.FindTag("Player"); // the object tagged "Player", or null
    }

    // OnLateUpdate runs after everything has moved this frame, so the camera never lags a frame behind.
    public override void OnLateUpdate(float dt)
    {
        if (target is not Entity t) return;
        Vector3 p = Position, tp = t.Position;
        float x = p.X + (tp.X - p.X) * Math.Min(1, dt * 6);        // close in on the hero quickly sideways
        float y = p.Y + (tp.Y + 1.5f - p.Y) * Math.Min(1, dt * 3); // and a bit more gently up and down
        Position = new Vector3(x, y, p.Z);
    }
}
```

`OnStart` runs once, before the first update. Moving part of the way to the target each frame gives a smooth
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
4. With the coin selected, **Create > Script > C# Script** (`Scripts/Coin.cs`), and write:

```csharp
using Ayana;

/// <summary>Collected when the player touches it.</summary>
public class Coin : Behaviour
{
    public override void OnTriggerEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Player") return;
        Entity.Destroy();
    }
}
```

`OnTriggerEnter` runs when another object starts overlapping this trigger. `other` is that object (`IsNone` when
it's already gone). For now the coin just disappears; the next chapter counts it.

**Now make it reusable.** You want many coins, and if you change one later, all of them should change. That's
what a **prefab** is for:

1. Right-click **Coin** in the Hierarchy > **Prefab > Create Prefab**. It's saved as `Prefabs/Coin.prefab`, and the coin in
   the scene becomes an instance of it.
2. Drag `Coin.prefab` from Assets into the scene as many times as you like, or select a coin and press **⌘D**
   (Ctrl+D) to duplicate it, then move it. Place coins along the level.
3. To change all coins: double-click `Coin.prefab` to open it, change it, save. Or change one instance and click
   **Apply** at the top of its Inspector. Fields changed on just one instance are marked with an accent bar; that
   instance keeps them.

## 9. The score on screen

Game UI is made of ordinary objects too, and they can have scripts like any other.

1. **Create > UI > Text.** This makes a **Canvas** (the root of a screen UI) with a **Text** element inside it.
2. Rename the text `Score`. In its Inspector:
   * **Text:** `Coins: 0`.
   * **Anchor:** pick **Top Left** from the anchor presets while holding **Alt**, which also moves it there. It
     now stays in the top-left corner on any screen size.
   * Pick a size and a color you like.
3. With **Score** selected, **Create > Script > C# Script** (`Scripts/Score.cs`). It keeps the score and shows it:

```csharp
using Ayana;

/// <summary>Keeps the score and shows it. It's on the "Score" text.</summary>
public class Score : Behaviour
{
    public int Points { get; private set; }

    public void Add(int points)
    {
        Points += points;
        UI.SetText("Score", $"Coins: {Points}");
    }
}
```

4. In `Coin.cs`, add a point before the coin is destroyed:

```csharp
    public override void OnTriggerEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Player") return;
        Scene.Find("Score")?.GetScript<Score>()?.Add(1);
        Entity.Destroy();
    }
```

* `Scene.Find(name)` finds an object by name, and `GetScript<Score>()` gets its `Score` script. That's how scripts
  talk to each other: any public method of one script can be called from another.
* `UI.SetText(name, text)` finds the UI element with that name and sets its text.
* `Points` is a property with `{ get; private set; }`: other scripts can read it but only `Score` can change it.
  It isn't a public field, so it doesn't appear in the Inspector.

To lay out UI visually, open the **UI Designer** tab (next to Game): drag elements on the canvas, resize them with
the handles and see the layout at different screen sizes. Everything about game UI, from buttons and menus to
health bars and gamepad navigation, is in [UI.md](../UI.md).

## 10. An enemy

1. Drag `slime.png` onto a platform with room to walk. Name it `Slime`, tag `Enemy`.
2. **Sprite Renderer:** **Columns** `2`, **Frame Count** `2`, **FPS** `3`, **Order** `5`.
3. **Add Component > Rigidbody 2D** (Dynamic, so it falls and stands on the ground), and **Collider 2D** with
   **Shape** `Box`, **Size** `0.8, 0.55`.
4. **Create > Script > C# Script** (`Scripts/Slime.cs`), and write:

```csharp
using Ayana;
using System.Numerics;

/// <summary>Walks back and forth around where it starts.</summary>
public class Slime : Behaviour
{
    public float Speed = 1.5f;
    public float Range = 2f; // how far it walks each way

    float startX;
    int dir = -1;

    public override void OnStart()
    {
        startX = Position.X;
    }

    public override void OnUpdate(float dt)
    {
        float x = Position.X;
        if (x < startX - Range) dir = 1;
        else if (x > startX + Range) dir = -1;
        Entity.Velocity = new Vector3(dir * Speed, Entity.Velocity.Y, 0);
        Entity.FlipX = dir < 0;
    }
}
```

5. Make it a prefab (**Create Prefab**) and place a few. Each one can have its own **Speed** and **Range** on its
   script card.

Now teach the hero about slimes. Add this method to the `Player` class, after `OnUpdate`:

```csharp
    // Two solid objects touched.
    public override void OnCollisionEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Enemy") return;
        if (Position.Y > other.Position.Y + 0.35f)
        {
            other.Destroy();                                              // landed on top: squash it
            Entity.Velocity = new Vector3(Entity.Velocity.X, 8, 0);       // and bounce
        }
        else
        {
            Game.Restart();                                               // hit from the side: start again
        }
    }
```

`Game.Restart()` starts the level again, as it was when Play began: the coins and slimes come back and the score
goes back to 0, because the Score text and its script are part of the level too.

## 11. Winning and losing

**Falling into a pit.** In `Player.cs`, add to the end of `OnUpdate`:

```csharp
        if (Position.Y < -10) // fell below the level
            Game.Restart();
```

(Put it before the method's closing `}`. Use a number a few units below your lowest floor.)

**The goal.**

1. Add a win message: **Create > UI > Text** again, name it `You Win`, give it the text `You win!`, make it big,
   and anchor it to the **Center** (hold Alt). Then untick the checkbox beside its name at the top of the
   Inspector to make it inactive: hidden until the game shows it.

   To keep editing a hidden element, click the **eye** on its row in the UI Designer's **UI Elements** panel. That
   shows it in the designer only; the game still starts with it hidden.

2. Drag `flag.png` to the end of the level. Name it `Goal`. **Add Component > Collider 2D**, tick **Is Trigger**.
3. **Create > Script > C# Script** (`Scripts/Goal.cs`):

```csharp
using Ayana;

/// <summary>The player reached the flag.</summary>
public class Goal : Behaviour
{
    bool won;
    double wonAt; // when the player arrived, in seconds

    public override void OnTriggerEnter(Entity other)
    {
        if (won || other.IsNone || other.Tag != "Player") return;
        won = true;
        wonAt = Engine.Time();
        UI.Show("You Win");
    }

    public override void OnUpdate(float dt)
    {
        if (won && Engine.Time() - wonAt > 3) // three seconds later, play again
            Game.Restart();
    }
}
```

`Engine.Time()` is the number of seconds since the game started; `UI.Show` makes a hidden UI element visible.

You now have a complete game: run, jump, collect, squash, win. Press Play and try it from start to finish.

## 12. Sound and music

**Sound effects** are one line each. In `Player.cs`, where the jump happens:

```csharp
        if (grounded && (Input.Pressed("space") || Input.Pressed("w") || Input.Pressed("up")))
        {
            vy = JumpSpeed;
            Audio.Play("Audio/jump.wav", 0.6f); // the file, and a volume from 0 to 1
        }
```

Add `Audio.Play("Audio/coin.wav");` in `Coin.cs` before `Entity.Destroy();`, and `Audio.Play("Audio/hit.wav");`
where the hero squashes a slime.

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
2. In `Coin.cs`, before `Entity.Destroy();`:

```csharp
        if (Scene.Find("Sparkles") is Entity sparkles)
        {
            sparkles.Position = Position;
            sparkles.Emit(12);
        }
```

**The finished scripts.** If something doesn't work, compare your `Player.cs` and `Coin.cs` with these. The other
scripts are the same as above.

<details>
<summary><code>Player.cs</code></summary>

```csharp
using Ayana;
using System;
using System.Numerics;

/// <summary>The hero: runs, jumps and animates.</summary>
public class Player : Behaviour
{
    // Tunable values: public fields appear on the script's card in the Inspector.
    public float Speed = 6f;
    public float JumpSpeed = 15f;

    // Frames in player.png: 0 standing, 1-4 running, 5 jumping.
    const int Idle = 0, Run = 1, Jump = 5;

    // True when there's something solid just below the hero's feet.
    bool OnGround()
    {
        Vector3 p = Position;
        foreach (float dx in new[] { -0.2f, 0.2f }) // one ray near each edge of the feet; skip our own body
            if (Physics.Raycast(p + new Vector3(dx, -0.35f, 0), p + new Vector3(dx, -0.6f, 0), Entity) is not null)
                return true;
        return false;
    }

    public override void OnUpdate(float dt)
    {
        float move = Input.Axis("horizontal"); // -1 (left) to 1 (right): A/D, arrows or a gamepad stick
        bool grounded = OnGround();

        float vy = Entity.Velocity.Y;
        if (grounded && (Input.Pressed("space") || Input.Pressed("w") || Input.Pressed("up")))
        {
            vy = JumpSpeed;
            Audio.Play("Audio/jump.wav", 0.6f); // the file, and a volume from 0 to 1
        }
        Entity.Velocity = new Vector3(move * Speed, vy, 0);

        // Face the way we're going.
        if (move < -0.1f) Entity.FlipX = true;
        else if (move > 0.1f) Entity.FlipX = false;

        // Pick an animation: Play(first frame, frame count, frames per second).
        if (!grounded) Entity.Play(Jump, 1, 0);
        else if (Math.Abs(move) > 0.1f) Entity.Play(Run, 4, 10);
        else Entity.Play(Idle, 1, 0);

        if (Position.Y < -10) // fell below the level
            Game.Restart();
    }

    // Two solid objects touched.
    public override void OnCollisionEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Enemy") return;
        if (Position.Y > other.Position.Y + 0.35f)
        {
            other.Destroy();                                              // landed on top: squash it
            Entity.Velocity = new Vector3(Entity.Velocity.X, 8, 0);       // and bounce
            Audio.Play("Audio/hit.wav");
        }
        else
        {
            Game.Restart();                                               // hit from the side: start again
        }
    }
}
```

</details>

<details>
<summary><code>Coin.cs</code></summary>

```csharp
using Ayana;

/// <summary>Collected when the player touches it.</summary>
public class Coin : Behaviour
{
    public override void OnTriggerEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Player") return;
        Scene.Find("Score")?.GetScript<Score>()?.Add(1);
        Audio.Play("Audio/coin.wav");
        if (Scene.Find("Sparkles") is Entity sparkles)
        {
            sparkles.Position = Position;
            sparkles.Emit(12);
        }
        Entity.Destroy();
    }
}
```

</details>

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
    --hold d@0.5-3 --hold space@1.2-1.3 --watch Player.position --watch Score.UiText.text --report json
```

It prints a report (JSON) with the hero's final position, the score's text, and every message and error. The run
is the same every time. It uses your scripts as the editor last compiled them; add `--build-scripts` to compile
them first.

## 15. Where to go next

* **Polish the hero:** add a short "coyote time" (jumping is still allowed a moment after leaving a ledge), a
  variable jump height (cut `Entity.Velocity.Y` when Space is released early) and a hurt flash using the Sprite
  Renderer's `Color`.
* **Menus:** a title screen and a pause menu with buttons. A button calls a public method of your scripts when
  clicked (`public void StartGame()`); see [Events: calling your scripts](../UI.md#events-calling-your-scripts).
* **More levels:** add scenes with **File > New Scene**. Keep the hero and HUD as prefabs so every level shares
  them.
* **The scripting guide:** [SCRIPTING.md](../SCRIPTING.md#c-scripts-m3), and the full C# API reference,
  [api/csharp.md](../api/csharp.md). Everything in the Inspector can be changed from a script
  (`if (Entity.SpriteRenderer is SpriteRenderer s) s.Fps = 12;`).
* **Debug it:** **Run > Attach Debugger** (F5) opens the project in your code editor, ready to attach to the
  Ayana editor: in VS Code, pick "Ayana: Attach C# (editor)" in Run and Debug. Then set breakpoints in your
  scripts and step through them while the game plays. See [Debugging](../SCRIPTING.md#debugging-c-and-c).
* **Other languages:** scripts can also be written in Lua or C++, and one object can mix them; see
  [SCRIPTING.md](../SCRIPTING.md).
* **Look at the templates:** **2D Platformer (C#)** is a finished version of this kind of game, with a level, a
  HUD drawn with sprites and a camera that stays inside the level. The **Top-Down RPG** template (Emberwood) is
  a larger game written in C#.
