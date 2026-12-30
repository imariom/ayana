# Workbench: a package, and a game that takes mods

Parcels ride a belt past three bins; push each into the one of its color and shape (D-409). Open `samples/Workbench` in the Project Hub and press
Play, or `ayana-player --project samples/Workbench`. **1**, **2** and **3** push, or a click on a pusher.

## The package

The belts are `Packages/workshop.belts`, which another project can take as it is (**Window > Packages > Add Package > From a Folder...**).

* **`Assets/Scripts/belt.lua`** is the component: whatever has a Rigidbody 3D and lies on the belt is carried along. Speed and direction are properties, and
  `reverse()` is there for other scripts. `Prefabs/Belt.prefab` is one, 2 long; put them end to end.
* **`Editor/belts.lua`** is what it adds to the editor:
  * **Window > Belts:** a panel with the speed of all of them, Reverse all, and Add a row.
  * **The Belt tool** in the Scene view: click where each goes, with Alt for one across.
  * **A section in the Inspector** of a belt: Reverse, and Add one after it.
  * **Tools > Belts > Reverse Selected.**
  * Each is one undo step.

## The mods

```
ayana-player --project samples/Workbench --mods samples/Workbench/Mods
```

* **Gold Parcels** adds a kind of parcel that any bin takes, for five points: its `Scripts/main.lua` calls the game's `add_kind`.
* **Night Shift** turns the lights down in its script, and has a darker wall in `Replace/Materials/wall.material`.
* The **Mods** button lists them. A click switches one on or off, from the next start.

In the packaged game, copy the two folders into the `Mods` folder beside its save data; the Mods page shows where that is.

It's written by `tools/samples/gen_workbench.py`. The `sample_workbench` test pushes a parcel into its bin and plays with the mods, and the editor's
`workbench` check uses the package's panel and Inspector section.
