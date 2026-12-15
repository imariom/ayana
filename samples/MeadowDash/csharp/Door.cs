// Door.cs: the end of a level. Fades out, saves where the game got to, and loads the next level; after the last
// one, the win: a banner, then back to the menu. The same as Door.lua and Door.cpp.
using Ayana;

public class Door : Behaviour
{
    const int LastLevel = 3;
    bool used;

    public override void OnTriggerEnter(Entity other)
    {
        if (used || other.Tag != "Player") return;
        used = true;
        int level = GameState.Level;
        Engine.Print($"game: level {level} done at frame {Game.Frame()} with score {GameState.Score}");
        Audio.Play("Audio/coin.wav", 1, 1.5f);
        Events.Emit("level_done", level);
        Leave(level);
    }

    async void Leave(int level)
    {
        if (level < LastLevel)
        {
            Save.Set("level", level + 1);
            Save.Set("score", GameState.Score);
            Save.Set("lives", GameState.Lives);
            Screen.Fade(1, 0.4f);
            await Wait.Seconds(0.5);
            Scene.Load($"Scenes/Level{level + 1}.scene");
        }
        else
        {
            Engine.Print($"game: won with score {GameState.Score}");
            Save.Remove("level");
            Events.Emit("won");
            await Wait.Seconds(2);
            Screen.Fade(1, 0.4f);
            await Wait.Seconds(0.5);
            Scene.Load("Scenes/Menu.scene");
        }
    }
}
