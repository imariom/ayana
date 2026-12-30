# Gameplay packages

Four packages of things that many games need (D-414 to D-416). They're scripts, not engine code: what's in them is yours to read and change. Each works alone, and they know each
other when they're on the same object. The sample [Caravan](samples/caravan.md) uses all four.

| Package | What it's for |
|---|---|
| `ayana.stats` | Health, stamina, speed and other numbers, what changes them for a while, and abilities that cost and cool down |
| `ayana.items` | Bags with places and stacks, things to use and to wear, trading, things to pick up, and a bag on the screen |
| `ayana.quests` | Things to do in steps, with what's needed before and what's given after |
| `ayana.dialogue` | Conversations with choices, as text files, in any number of languages, and a box that shows them |

**To install one,** open **Window > Packages** and give it the folder `packages/ayana.stats` of the engine's repository, or its Git address,
`https://github.com/imariom/ayana.git#main:packages/ayana.stats`. A copy goes into your project, and stays as it is until you update it.

**To use one,** put its script on an object: `Packages/ayana.stats/Scripts/stats.lua` and so on. Under it, the Inspector shows the file it reads, offers to make one, and says what's wrong with it.
Other scripts of the project get at it with `e:script("stats")`, whose functions are called with a dot: `e:script("stats").add("health", -10)`.

The scripts are Lua. C# and C++ scripts share a project with them, and hear their events, but can't call them.

## Stats: `stats.lua`

`Data/stats.json`. Characters with the same `file` begin alike.

```json
{ "health": { "max": 100 }, "stamina": { "max": 50, "regen": 8, "wait": 1 }, "speed": 4 }
```

One with a `max` is spent and filled again; `regen` fills it, so much a second, once nothing took from it for `wait` seconds; `value` is what it begins with, if not all. One without is a plain number.

| | |
|---|---|
| `get(name)`, `max(name)`, `part(name)`, `has(name)` | what it is now, the most it can be, 0 to 1 for a bar, whether there's one |
| `set(name, value)`, `add(name, amount)` | `add` gives back how much it really changed |
| `modify(name, {plus, times, seconds})`, `unmodify(which)` | changes it for some seconds, or until it's taken back: the max of the first kind, the number of the second |
| `flow(name, amount, seconds)` | an amount spread over some seconds, such as poison |
| `apply(effects)` | what files say: `{"health": -10, "speed": {"times": 0.5, "seconds": 3}, "stamina": {"amount": 20, "over": 4}}` |
| `saved()`, `restore(from)` | a table for a save file, and back |

Events: `stat:health` when it changed, `stat_empty:health` when it's 0. They come with the object.

## Abilities: `abilities.lua`

`Data/abilities.json`, beside a `stats.lua` that pays for them.

```json
{ "dash": { "cost": { "stamina": 20 }, "cooldown": 2, "self": { "speed": { "times": 3, "seconds": 0.3 } } },
  "sting": { "cost": { "mana": 5 }, "cooldown": 1, "range": 8, "target": { "health": -12 } } }
```

| | |
|---|---|
| `use(name, target?)` | true, or false and why: `unknown`, `cooling`, `no target`, `too far`, or the stat there's too little of |
| `can(name, target?)`, `cooling(name)` | the same without doing it, and the seconds until it can be used again |
| `learn(name)`, `knows(name)` | with `knows_all` off, only what was learned can be used |
| `about(name)`, `target()` | what the file says of it, and whom the last one was used on |
| `saved()`, `restore(list)` | what was learned |

`self` and `target` go to `stats.apply`. The look, the sound and the rest are your script's: it hears `ability:dash`.

## Inventory: `inventory.lua`

`Data/items.json`. The same script is a player's bag, a chest or a shop.

```json
{ "coin": { "name": "Coin", "stack": 999 },
  "bread": { "name": "Bread", "stack": 10, "price": 4, "use": { "health": 20 } },
  "hat": { "name": "Sun Hat", "wear": "head", "gives": { "shade": { "plus": 3 } } } }
```

| | |
|---|---|
| `add(id, n?)`, `fits(id, n?)` | `add` gives back how many had no room |
| `remove(id, n?)`, `has(id, n?)`, `count(id)` | `remove` takes all of them, or none and says false |
| `at(place)`, `places()`, `move(from, to, n?)` | what's in a place, how many places, and to another one |
| `give(other, id, n?)`, `buy(other, id, n?, price?, money?)` | to another inventory, and from one. `buy` is all or nothing: false, with `none`, `money` or `room` |
| `use(place)`, `wears(where)`, `undress(where)` | eats, drinks or puts on; what's worn there; back into the bag |
| `about(id)`, `saved()`, `restore(from)` | all that the file says, also what you added there |

Events: `inventory` when something changed, `item_used:bread`, `item_worn:hat`.

**`pickup.lua`** on an object with a trigger collider gives whoever comes there what it holds; with `by_touch` off, only `take(who)` does.
**`Prefabs/Bag.prefab`** shows an inventory: `scene.find("Bag"):script("bag").show(player)`, and `hide()`. `icon` (a texture) and `color` in the file are for it. It's a prefab like any other: change how it looks.

## Quests: `quests.lua`

`Data/quests.json`.

```json
{ "water": { "name": "Water for the well", "after": ["welcome"],
    "steps": [ { "text": "Find 3 water skins", "have": "skin", "count": 3 },
               { "text": "Bring them to Mira", "on": "talked:Mira", "take": { "skin": 3 } } ],
    "gives": { "coin": 5 }, "next": "beacon" } }
```

A step ends when so many of an item are there (`have`), when an event came `count` times (`on`; `from` is the object or value it has to come with), or when a script says `advance("water")`. Any event will do:
one of these packages', or one your script sends.

| | |
|---|---|
| `start(id)`, `advance(id)`, `fail(id)` | `start` is false when it isn't `open` |
| `state(id)`, `is(id, state)`, `open(id)` | `new`, `active`, `done` or `failed`; whether it can be started |
| `step(id)` | what to do now, how much of it is done, and how much it takes |
| `list(state?)`, `about(id)` | the ids of the active ones or others, and what the file says |
| `saved()`, `restore(from)` | |

Events: `quests` when anything changed, and `quest_started:water`, `quest_step:water`, `quest_done:water`, `quest_failed:water`.

## Dialogue: `dialogue.lua`

A conversation is a text file, on the player's object. `Prefabs/Talk.prefab` in the scene shows it: `player:script("dialogue").start("Talks/mira.txt", mira)` is all.

```
# The keeper of the well.
== start
? quest.water is done -> thanks
Mira: The well is dry, {name}.
* I'll find water. -> yes
* [item.coin >= 5] Here are 5 coins, buy some. -> paid
* Goodbye.

== yes
! start water
Mira: Thank you!
```

| | |
|---|---|
| `== name` | a part. It begins at `start`, and ends at a part's end or with `-> end` |
| `Mira: words` | someone says something. `{name}` and `{item.coin}` are filled in |
| `* words -> part` | something to answer, `[when]` it can be |
| `? when -> part` | goes there when it's so |
| `! what` | does something: `set met`, `add visits 1`, `give bread 2`, `take coin 5`, `start water`, `advance water`, `fail water`, and `do ring`, which scripts hear as `dialogue_do:ring` |

What it can ask: `item.<id>`, `quest.<id>`, `stat.<name>`, and values it has `set`, with `is`, `not`, `and`, `=`, `<`, `>=` and so on.

**Translations.** **Window > Dialogue** lists the project's conversations, says what's wrong with them, and **Give keys** puts a key at the end of each line, `@mira.start.1`, and the words into
`Localization/en.strings`. Translate that file; a line without a translation is said as it's written.

For a box of your own: `line()` (`who`, `text`), `choices()`, `go_on()`, `choose(n)`, `stop()`, `talking()`, `with()`, and `get` and `set` for its values. Events: `dialogue` when there's something new to show,
`talked:Mira` when it's over.
