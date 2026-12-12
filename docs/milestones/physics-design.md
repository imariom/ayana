# Polish phase 4, physics (2D): findings and design

> **Status:** approved (D-129): rays skip triggers by default, interpolation is on by default, one-way platforms
> are in this phase (step 4.5), joints and polygon colliders later. Step 4.1 is done (D-130): F1, F2 and F10
> are fixed and tested. Step 4.2 is done (D-131): F3, F4 and F5.
> Step 4.3 is done (D-132): F9. Step 4.4 is done (D-133): F8.
> Step 4.5 is done (D-134): F6, F7 and one-way platforms. Step 4.6 is done (D-135): F11.
> Step 4.7 is done (D-136): the Sandbox's Physics.scene, tests for every finding, the step cost measured. **The
> phase is complete.**

## What breaking it showed (at `41047d8`, macOS, Box2D v3.2.0)

Each case was a small scene stepped through `PhysicsSystem2D` exactly as the editor and player step it (fixed
1/60 s steps). The probes become regression tests as each fix lands.

### Wrong results

| # | What a user does | Result |
|---|---|---|
| F1 | Casts a ray (`physics.raycast`) | It always acts as if the ray were on layer 0. Shapes on a layer that doesn't collide with layer 0 are invisible to every ray, and a script can't choose which layers to look for. |
| F2 | Casts a ray down to check for ground while standing in a trigger (coin, shrine zone) | The ray **hits the trigger**, so the player counts as on the ground: both sample platformers allow jumping in mid-air inside a trigger. (A ray that starts inside the player correctly skips the player.) |
| F3 | Changes an object's **layer** during Play (Inspector) | No effect: the body keeps its old layer until Stop. |
| F4 | Changes a **Rigidbody 2D or Collider 2D** field during Play: in the Inspector, or from a script (`self.RigidBody2D.gravity_scale = 0`) | No effect. Gravity scale, size, body type, trigger and friction are read once, at Play. The Inspector shows the new value; the game ignores it. |
| F5 | Moves a body to a new place from a script while it's **asleep** (it has been resting for about a second) | It **hangs in the air**: teleporting doesn't wake it. Respawning a player who stood still is enough to hit this. |
| F6 | Moves a **kinematic platform** by setting its position from a script | What stands on it isn't carried: the platform slides out from under it. Setting the platform's velocity instead works (the rider stays within 0.2 units). |
| F7 | Fires a fast small object (300 units/s) at a thin **moving** object | It passes through. Against static walls it stops correctly. There is no "fast-moving" option on Rigidbody 2D. |

### Looks wrong

| # | Case | Result |
|---|---|---|
| F8 | A body moving steadily, on a **120 or 144 Hz display** (every recent MacBook and many monitors) | **Stutter.** Physics steps at 60 Hz and objects jump to each step's pose: at 144 Hz, 85 of 144 frames show no movement and the rest jump twice as far. Nothing smooths between steps. |

### Missing

| # | What | Today |
|---|---|---|
| F9 | Gravity | Fixed in the code at (0, -20), in four places (editor, player, headless player, defaults). |
| F10 | "What's inside this circle or box?" | Not possible: scripts only have a ray. |
| F11 | Seeing and editing colliders in the Scene view | Outlines are drawn only for objects that have a collider and no sprite. Sizes are edited only as numbers in the Inspector. No way to see colliders during Play. |

### Fine

* **Stacking:** 12 crates stay standing for 10 s (the top settles 0.09 units low, Box2D's normal contact
  overlap).
* **Fast objects against static walls** don't pass through (Box2D's continuous collision against static shapes).
* **Floors made of many boxes** (tile layers, rows of ground colliders): a sliding box doesn't catch on the
  seams.
* **Triggers** see kinematic bodies, and every crash from damaged values was fixed in phase 2 (D-092).
* Frame spikes are capped at 0.25 s, so a debugger pause doesn't cause a burst of catch-up steps.

## Design

All of it follows the existing rules: every editor change goes through the command and undo system, the script
API comes from the reflection manifest (Lua, C# and C++ together), and **existing scenes behave as before**
unless a fix corrects behaviour that was plainly wrong (F1 to F6).

### 4.1 Rays and queries that do what they say (F1, F2, F10)
* `physics.raycast(from, to, options)`, with optional settings: **layers** (which layers to hit; by default all
  of them), **triggers** (hit triggers or not; **by default not**), and **ignore** (an object to skip, usually
  `self`).
* New: `physics.overlap_circle(center, radius, options)` and `physics.overlap_box(center, size, angle,
  options)` return the objects found, nearest first, with the same options.
* C#: `Physics.Raycast(...)`, `Physics.OverlapCircle(...)`, `Physics.OverlapBox(...)`, plus `RaycastOptions`.
  C++ gets the same through the generator.
* Default behaviour change: rays stop hitting triggers. That fixes F2 in both samples without touching their
  scripts. A script that relied on rays seeing triggers passes `triggers = true`.

### 4.2 Changes during Play take effect (F3, F4, F5)
* After each script update and each Inspector edit, the physics system compares each object's Rigidbody 2D,
  Collider 2D and layer with what it built. If they differ, it **rebuilds that object's body**, keeping its
  position, velocity and rotation. Comparing values catches every writer (Inspector, scripts, undo) without each
  one having to remember to say so. Emberwood has 59 bodies, so the cost is negligible; it is measured in 4.7.
* Moving or rotating a body from a script **wakes it** (F5).
* With this, Stop still restores the scene as it was before Play (unchanged), and "keep Play mode changes"
  keeps them as before.

### 4.3 Gravity as a project setting (F9)
* **Project Settings > Physics:** gravity (x, y), default (0, -20) so nothing changes. It's saved in the project
  file and read by the editor, the player and the headless player.
* Scripts: `physics.gravity`, get and set, for gravity switches and underwater areas.

### 4.4 Smooth motion on fast displays (F8)
* Each moving body's drawn position is **blended between its last two physics steps** by how far the frame is
  into the next step (interpolation, as Unity and Godot do). On by default, because the stutter is a defect.
  A per-body **Interpolate** switch turns it off, for example for pixel-perfect sprites that must land on
  pixels.
* What scripts see: `position` reads the smoothed value (at most one step, 1/60 s, behind the body). Rays,
  overlaps and collisions always use the body itself. Setting `position` still teleports the body.

### 4.5 Rigidbody 2D: fast objects and moving platforms (F6, F7)
* **One-way** switch on Collider 2D (D-129): things pass up through it from below and land on top. Its
  direction follows the object's rotation.
* **Continuous** switch (Box2D's "bullet") for small fast objects: arrows, bullets, a ball. Off by default
  because it costs more.
* A **kinematic** body moved by setting its position is moved by velocity over the next step instead of being
  teleported, so riders are carried (Box2D's `b2Body_SetTargetTransform`). Kinematic platforms work however the
  script moves them.

### 4.6 Colliders in the Scene view (F11)
* The selected objects' colliders are always outlined (sprite or not), with **handles**: box edges and corners,
  circle radius, capsule height and width, and the offset by dragging the middle. Each drag is one undo step.
* **Show Colliders** in the Scene and Game view menus draws every collider, during Play too, with triggers in a
  different color. Colors are theme tokens.

### 4.7 Proof, measurement and docs
* Every finding above gets a test that fails without its fix; the probes are the start of them.
* A physics demonstration in Sandbox: a moving platform, a ground check that ignores a coin trigger, a gravity
  switch, and something fast hitting a moving target.
* Measure the step cost in Emberwood and in a 1,000-body scene, in Release, and record it.
* SCRIPTING.md, the C# API page, the tutorials and the samples are updated to match.

## Questions for the owner

1. **Rays stop hitting triggers by default** (4.1). This fixes the mid-air jump in both samples. Agree?
2. **Interpolation on by default** (4.4). It ends the stutter on 120 and 144 Hz screens; scripts reading
   `position` see a value up to 1/60 s behind. Agree?
3. **Joints, polygon colliders and one-way platforms** aren't in the engine. My recommendation: **one-way
   platforms now** (a platformer staple, small: one switch on Collider 2D), and **joints and polygon colliders
   later** (they need their own editing tools). Which, if any, do you want in this phase?
