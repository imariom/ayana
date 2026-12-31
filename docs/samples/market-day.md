# Market Day: a crowded square, for everyone

A square with ten stalls and 240 people who each go their own way (D-386), a shopping list, and a menu with settings that let more people play (D-382). Open `samples/MarketDay` in the Project
Hub and press Play, or `ayana-player --project samples/MarketDay`. **WASD** walks, **E** buys what's on the list, **Tab** opens the settings.

* **The crowd** is made by `Scripts/crowd.lua` from the six people named Kind. Each copy is an object of its own, with its own pace: it walks to a stall (`walk_to`), looks at it for a while, and goes on. The
  script asks only 20 of them a frame whether they've arrived. Set **count** on the object Crowd to have more. On an Apple M5, Release, at 2560 x 1440, 240 people run at the display's 60 frames a second.
* **They don't walk in step,** through Start Anywhere in their Animator 3D and the clip's speed, which follows each one's pace.
* **The shopper walks on the same Navigation Mesh,** so the crowd makes way. **Avoid** is off for the shopper alone: a player wants to go where the stick points.
* **The Navigation Mesh is a file,** `Scenes/Main.navmesh`. Without one it's made when the game starts, which takes a moment. After moving a stall, press **Build** in its Inspector.
* **People are made a few in each frame,** behind a black screen that then fades away. A script that works for a second without a break is stopped, and on a slow computer a whole crowd at once can take that long.
* **The list hangs a little crooked,** by its Rotation, and a stamp lands on it when everything is bought: a UI Tween with Scale, Rotate and Fade (D-440).
* **The settings** are `Scripts/settings.lua`: text size, interface size, captions, less motion and colors. One line hands each to the engine, and one keeps it in the save, so they're there in the next game.
* **It speaks three languages** (D-441): **Language** in the settings goes from English to Arabic to Hindi. The texts are in `Localization/`, one file each; a UI Text's **Key** names its line, and scripts ask `text.get`. The two Noto fonts in `Fonts/`
  are used wherever Inter lacks a character: no text names them. In Arabic the list begins at the right.
* **The list has emoji** (D-442), from a font in `Fonts/` with just a few of them.
* **Captions come from the sounds:** the bell, the fountain and the crowd have a **Caption** on their Audio Source. The keepers' calls are only captions, with the stall's name as the speaker.
* **Less motion** keeps the picture still when the tower's bell strikes, six seconds after the start and every 40 after that. The script doesn't ask: `camera.shake` knows.
* **Colors never tell alone.** Green and red apples look alike to many people, so the name of a stall shows when you're near. With Ayana's editor, View > Show > Game View Seen With shows the square as they see it.
* The people's clothes are the explorer's, with other colors on its vertices. It's all written by `tools/samples/gen_marketday.py`; the `sample_marketday` test checks the files are what it writes, that the list can be
  done, the crowd, and the menu with the mouse.
