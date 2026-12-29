# Milestone 7, together and extended: plan

> **Status:** approved by the owner on 2026-12-30. The tasks, with what counts as done, are 7.1 to 7.4 in [TODO.md](../../TODO.md).

**Goal:** games that people play together, and an engine that others can add to. The last two features are then built on the
first two: enemies whose decisions the host makes, and gameplay parts that are packages.

## Order

The owner's.

| Step | Task | Size | What it needs that isn't here |
|---|---|---|---|
| 1 | 7.1 Multiplayer | XL | GameNetworkingSockets (BSD), and what it needs |
| 2 | 7.2 Plugin API, packages and mods | XL | More than one folder of assets in a project |
| 3 | 7.3 Behavior trees and AI perception | L | Nothing: the Material Graph's node canvas is ready |
| 4 | 7.4 Gameplay frameworks | XL | 7.2 |

## 7.1 Multiplayer

The host decides. Every player's computer runs the game, but only the host's copy is true; the others show it, and run their own
character ahead so that it answers at once. A host is a player's own game, or `ayana-player --headless` as a server.

| Part | What | Shows that it works |
|---|---|---|
| a | **The connection** (`engine/net`): host, join, leave, messages that must arrive and ones that may not, a simulator of lag and loss | A test with 5% loss and 100 ms |
| b | **Shared objects:** a Network Object component, which of its values are shared, objects made and removed by the host, late joiners | Two scenes in one test end up alike |
| c | **Movement:** others are smoothed between what was heard; one's own character is predicted, and put right when the host disagrees | The error stays small, and goes, at 150 ms with loss |
| d | **Scripts:** `net.host`, `net.join`, calls on the host and on everyone, events, in Lua, C# and C++ | The scripts' tests, in all three |
| e | **Editor:** Play with 2 to 4 players, a Network panel, lag to try with | A scripted check |
| f | **Dust Relay,** the sample; manual and tutorial | A playtest with two players without a window |

**Not in it:** joining over the internet by a code (it needs a service that someone runs and pays for), voice, and undoing whole
physics worlds. Objects that physics moves belong to the host.

**The risk was c:** a predicted character that the host disagrees with. It was tried first, right after a and b, and works without
replaying inputs (D-400).

## 7.2 Plugin API, packages and mods

* **A package** is a folder with a `package.ayana` (name, version, what it needs), from a folder, a zip or a Git address. The project
  lists what it uses and a lock file says exactly which. There's no shop: that would be a service.
* **For games:** assets, scripts, prefabs, shaders and components, in Lua, C# or C++.
* **For the editor:** panels, menu items, Inspector sections, importers and Scene view tools. What they change goes through undo, and
  none of it reaches a game.
* **The Package Manager** installs, updates and removes, and shows what a package holds before it's installed.
* **Mods:** a game's maker allows them or not. Players put them in the game's own folder. Lua in its sandbox and assets only: C# and
  C++ could do anything on someone's computer.
* **Workbench,** the sample.

## 7.3 Behavior trees and AI perception

* **A `.behavior` file** that can be read and compared, with a blackboard; steps that are built in, and ones written as scripts.
* **Its editor** on the node canvas of the Material Graph. While the game plays, the steps that run light up.
* **Perception:** sight, hearing and harm, with what was noticed and when, in 2D and 3D, drawn in the Scene view.
* **Night Watch,** the sample.

## 7.4 Gameplay frameworks

Four packages, none of them engine code, each usable alone and together with others: abilities and stats, inventory and items,
quests, and dialogue with translations. **Caravan,** the sample, uses all four.

## The samples' character

Dust Relay, Night Watch and Caravan have the owner's desert explorer: fifteen pieces of gear on one skeleton, with twenty clips. It's
57 MB and 121,000 triangles, more than all samples together, so they get a lighter copy that a tool makes from it. The owner
confirmed on 2026-12-30 that it may be in this repository.

## Rules for the whole milestone

Those of [Milestone 5](look-plan.md#rules-for-the-whole-milestone) and [6](tools-plan.md#rules-for-the-whole-milestone) hold. And:

* **A game that isn't online opens no connection** and pays nothing each frame.
* **What comes from the network is untrusted.** Every message's size and contents are checked, and tests send broken ones.
* **Nothing is sent to anyone but the players' own games.** No service of ours or of anyone else is contacted.

## What can't be tested here

Two computers over a real network: this Mac can only play against itself. It's asked of the owner, with the Windows laptop. What
couldn't be tried is said, in the decision and in FEATURES.md.
