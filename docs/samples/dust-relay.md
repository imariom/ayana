# Dust Relay: playing together

A relay in a desert needs power cells, and a dust storm is on its way (D-403). One to four explorers fetch the cells before it arrives, each on their own computer. Open `samples/DustRelay` in
the Project Hub.

## Play it

* **In the editor:** Run > Players > 2 Players, then Play. A second window opens for the other player. Window > Network has the number of players too, with their ping, and sliders for a bad connection.
* **On two computers:** both start the game (`ayana-player --project samples/DustRelay`, or a packaged one). One chooses **Host a game**; the address to type for the others is on the screen, and again
  after Escape. The others type it and choose **Join it**. The computers need to be on the same network, and the host's firewall has to let the game in (UDP port 7777).
* **A server without a window:** `ayana-player --project samples/DustRelay --server`.
* **Alone:** Play alone. It's the same game with the same scripts.

**WASD** goes, **Shift** sprints, **Space** jumps, the mouse looks around. **E** takes a cell, puts it down, or gives it to the relay.

* A cell is heavy. With another explorer beside the one who carries it, both are fast.
* The dust takes your air, faster as the storm comes. At the relay and under the tents it comes back.
* Whoever is out of air needs a friend beside them for two seconds. Without one, they wake up at the relay after ten.
* The bar at the top shows where things are: amber is the relay, violet the nearest cell, the small ones the other explorers.

## How it's made

* **`Scripts/game.lua`** has the rules, and only the host runs them (`net.is_host()`). It makes an explorer for each player and gives it to them (`net.set_owner`), and sets what everyone reads: the
  cells brought and the time left on the object Game, the air on each explorer (`net.set`).
* **`Scripts/explorer.lua`** is on every explorer. `on_fixed_update` moves it by its own player's input, so it answers at once on their computer and the host agrees. The camera's direction goes along
  with `net.set_input("yaw", ...)`. `on_update` chooses the animation from how the explorer moves, the same on every computer.
* **`Prefabs/Explorer.prefab`** and **`Prefabs/Cell.prefab`** have a Network Object: that's why everyone sees them. A cell never moves, so its movement isn't shared. The one on an explorer's back is a
  part of the explorer that each computer shows when the value `carrying` is set.
* **`Scripts/menu.lua`**, **`follow.lua`** and **`storm.lua`** have no Network Object. The menu, the camera and the dust are each computer's own.
* **What happens once** is a message: `net.send_all("brought", explorer)`, heard as `"net:brought"`, plays a sound.

The scene is written by `tools/samples/gen_dustrelay.py`. The explorer is the owner's own character, made lighter once by `tools/samples/make_explorer.py`: fifteen pieces of gear on one skeleton in one
file of 7.4 MB, with 20 animations. The `sample_dustrelay` test starts a server and two players, and one of them brings the first cell.
