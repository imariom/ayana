// Menu.cs: the main menu (Scenes/Menu.scene). Applies the saved settings, starts the music, and offers Continue
// when there's a saved game. The same as Menu.lua and Menu.cpp.
using Ayana;

public class Menu : Behaviour
{
    bool starting;

    static void ApplySavedSettings()
    {
        Text.SetLanguage(Save.Get("language", Text.Language()).AsString);
        foreach (string group in new[] { "master", "music", "effects" })
            Audio.SetVolume(group, (float)Save.Get($"volume.{group}", 1).AsNumber);
        Display.SetFullscreen(Save.Get("fullscreen", false).AsBool);
    }

    async void Start(int level, int score, int lives)
    {
        if (starting) return;
        starting = true;
        GameState.Score = score;
        GameState.Lives = lives;
        Screen.Fade(1, 0.4f);
        await Wait.Seconds(0.5);
        Scene.Load($"Scenes/Level{level}.scene");
    }

    public override void OnStart()
    {
        ApplySavedSettings();
        Music.Play("Audio/music.wav", 1);
        Screen.Fade(0, 0.4f);
        bool saved = Save.Has("level");
        UI.Show("Continue", saved);
        Engine.Print($"game: menu at frame {Game.Frame()}, continue {(saved ? "true" : "false")}, language {Text.Language()}");
    }

    public void ContinueGame()
    {
        int level = (int)Save.Get("level", 1).AsNumber;
        Engine.Print($"game: continue at level {level}");
        Start(level, (int)Save.Get("score", 0).AsNumber, (int)Save.Get("lives", 3).AsNumber);
    }

    public void NewGame()
    {
        Engine.Print("game: new game");
        Save.Remove("level");
        Start(1, 0, 3);
    }

    public void OpenSettings()
    {
        if (!Scene.IsLoaded("Scenes/Settings.scene")) Scene.LoadAdditive("Scenes/Settings.scene");
    }

    public void Quit()
    {
        Engine.Print($"game: quit at frame {Game.Frame()}");
        Game.Quit();
    }
}
