# Berry Bump: two on one screen

![Coral bumps Teal, whose berries fly](../images/berry-bump.png)

Two round creatures gather berries on a small island (D-455). One plays alone, until a second player joins and the screen splits. It's **written three times: in Lua, C# and C++**, and the three play the same.

## Play

Make a project for the language you want, then open it in the editor or play it:

```sh
python tools/samples/export_sample.py samples/BerryBump lua    BerryBump-Lua
python tools/samples/export_sample.py samples/BerryBump csharp BerryBump-CSharp   # needs the .NET SDK
python tools/samples/export_sample.py samples/BerryBump cpp    BerryBump-Cpp      # needs a C++ compiler
ayana-editor --project BerryBump-Lua
ayana-player --project BerryBump-CSharp --build-scripts
```

| | Go | Jump | Bump |
|---|---|---|---|
| Alone | WASD, arrows or the stick | Space, pad A | Shift, pad X |
| Two on the keyboard: Coral | WASD | Space | Left Shift |
| Two on the keyboard: Teal | arrows | Enter | Right Shift |

**A second player joins** with Enter, or with Start on a gamepad, also in the middle of a round.

* Run to a bush to take its berry. You carry up to five on your head, and each makes you a little slower.
* Bring them home to the basket of your color. They only count there.
* Bump into the other one, and what they carry flies off. Whoever is there first picks it up.
* Every 12 seconds a golden berry appears on the hill. It fills you up to five.
* In the sea you lose what you carry.

A round takes a minute.

## How it's made

* **Split screen (D-452).** `Camera One` has the whole screen. `Camera Two` has the right half, and is switched off. When someone joins, `Garden` switches it on and gives the first one the left half.
* **Input for each player (D-453).** The actions are `move`, `jump` and `bump`. `Pip` asks for them with its player's number. `input.set_devices` says who plays with what: with two on one keyboard, `jump` is Space for the left half and Enter for the right.
* **Faces and bodies (D-454).** Each creature's model has the shapes Blink, Smile, Open, Squash and Stretch. All its parts share them by name, so the eyes squash with the body. `Pip` sets them with `set_morph`. A spring decides how flat the body is:
  a landing pushes it down, a jump stretches it. Select `Pip One Look` and try the sliders under its Mesh Renderer.
* **Who does what.** `Garden` has the rules: the berries, the scores, the cameras and the words on the screen. Each `Pip` only moves and looks. They talk through events (`begin`, `home`, `fell`, `bumped`) and a little shared state: `game.state` in Lua, `GameState.cs` in C#
  and `GameState.h` in C++.

`tools/samples/gen_berrybump.py` writes the scene, the sounds and the models. The `sample_BerryBump` test plays a whole round in each language with injected keys: the second player joins, berries are brought home, one is bumped and falls in the sea, and the round ends. All three must report the same.
