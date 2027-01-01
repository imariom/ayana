# Night Watch: guards that see, hear and search

Three star maps are kept in an old observatory at night, and three guards walk around it (D-413). Take the maps and leave by the gate, unseen. Open `samples/NightWatch` in the Project Hub.

## Play it

**WASD** goes, **Shift** runs, **C** crouches and stands up again, the mouse looks around. **Q** throws a pebble, **E** takes a map or leaves, **Escape** opens the menu.

* The bars at the bottom left say how well you're seen, and how sure the guards are that they see someone.
* In the dark and crouching you're harder to see. Crouching behind a hedge or a crate, they can't see you at all.
* Running is heard from far away, walking only from near, and crouching not at all.
* The picture at the top right is what an owl sees, high above the grounds.
* A pebble makes whoever hears it go and look. You have five.
* A guard's lantern turns amber when it wonders about something, and red when it's after you. It then calls the others who are near.
* Whoever is caught is back at the gate. The maps taken so far are kept.

## How it's made

* **`Guard.behavior`** is what each guard does, from the most important down: chase whoever it sees, look for them where they were last, go and look at a noise, come when another calls, walk its round.
  Open it in the Behavior panel and press Play: what the selected guard is doing is green. All three guards share this file. The value `round` holds the object whose children are the
  points of a guard's own round.
* **Senses** on each guard is how far and how wide it sees, and how long it takes to be sure. **Noticeable** on the explorer is how well they're seen.
* **`Scripts/guard.lua`** has what only this game knows: `call` and `catch`, which the tree does with `do`, and the lantern's color from `senses.how` and `senses.target`.
* **`Scripts/explorer.lua`** makes the noises of steps with `senses.noise`, and sets `Noticeable` from the light where the explorer is (`lighting.at`) and whether they crouch.
* **`Scripts/game.lua`** has the rules, the pebble and the words on the screen.
* **The owl** is a second Camera, that looks straight down and draws into `Textures/owl.picture` ten times a second. A UI Image shows it like any texture (D-451).
* **Navigation** has no file: the map of where one can walk is made from the scene's colliders when the game starts.

To change how the guards behave, change the file: `cooldown`, the speeds, `chance`, or a step of your own. To make them easier or harder, change their Senses.

The scene is written by `tools/samples/gen_nightwatch.py`. The explorer is the one from [Dust Relay](dust-relay.md). The `sample_nightwatch` test has the guards walk their rounds, see someone standing
behind a hedge but not someone crouching there, go to a pebble, and bring back whom they catch, and carries all three maps out.
