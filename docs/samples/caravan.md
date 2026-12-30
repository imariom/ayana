# Caravan: quests, conversations, a bag and a shop

The well of an outpost in the desert is running dry, and the caravan that brings water can't find it (D-417). Talk to Mira by the well. Open `samples/Caravan` in the Project Hub.

## Play it

**WASD** goes, the mouse looks around, **Shift** dashes, **E** talks and takes, **Tab** opens the bag, **Escape** opens the menu and saves. The menu has English and Portuguese.

* The sun drinks from you. Shade stops it: the tents and the old tower. A hat and a cloak slow it down, a flask gives some back, and the well fills you up.
* What there is to do is at the top left. A beam of blue light stands over each lost water skin.
* **Mira** has the story, **Omar** sells, **Zuri** teaches something if you can show her a dash or three.
* If the water runs out, you wake up at the well. Nothing is lost.
* The game saves every ten seconds, and *Go on* in the menu continues.

## How it's made

It's put together from the four packages in `Packages`, which are copies of those in the engine's `packages/` ([reference](../GAMEPLAY.md)). Nearly all of the game is in files:

* **`Data/stats.json`**: water, breath, shade and speed. **`Data/abilities.json`**: the dash, which is speed for a moment, and the cloak, which is shade for a while.
* **`Data/items.json`**: coins, skins, flasks, the hat, which gives shade when it's worn, and oil.
* **`Data/quests.json`**: four quests. *Lost water* waits for three skins in the bag, then for a talk with Mira. *Like a lizard* waits for `ability:dash` three times.
* **`Talks/*.txt`**: what each person says, when they say it, and what follows. Omar's shop is four choices with `take coin` and `give`. **Window > Dialogue** shows them.
* **`Localization/*.strings`**: all words, in both languages.

What only this game knows is in **`Scripts/game.lua`**: the sun, who's near, the menu, and saving, which is each package's `saved()` in one file. The **Explorer** has the packages' five scripts and
`explorer.lua`, which walks at the speed that stats say. The bag and the box for conversations are the packages' prefabs, put into the scene when it starts.

Things to try: another item for Omar, a quest that begins after the beacon (`"after": ["beacon"]`), a third language.

The scene is written by `tools/samples/gen_caravan.py`, and the explorer is the one from [Dust Relay](dust-relay.md). The `sample_caravan` test plays the whole story, goes on from its saved game in Portuguese,
stands in the sun and in the shade, and dashes.
