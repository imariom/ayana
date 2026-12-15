// Hud.cs: the score, lives and level name (Scenes/Hud.scene, which each level adds), and the pause menu. The same
// as Hud.lua and Hud.cpp.
using Ayana;

public class Hud : Behaviour
{
    static void ShowScore() => UI.SetText("Score", $"{Text.Get("hud.score")}: {GameState.Score}");
    static void ShowLives() => UI.SetText("Lives", $"{Text.Get("hud.lives")}: {GameState.Lives}");
    static void ShowLevel() => UI.SetText("Level Name", $"{Text.Get("hud.level")} {GameState.Level}");

    static void SetPaused(bool paused)
    {
        if (paused) Game.Pause(); else Game.Resume();
        UI.Show("Pause Menu", paused);
        if (!paused && Scene.IsLoaded("Scenes/Settings.scene")) Scene.Unload("Scenes/Settings.scene");
        Engine.Print($"game: {(paused ? "paused" : "resumed")} at frame {Game.Frame()}");
    }

    public override void OnStart()
    {
        ShowScore();
        ShowLives();
        ShowLevel();
        Events.On("score", () =>
        {
            ShowScore();
            // A little pop on the score.
            if (UI.Find("Score") is Entity score) Tween.To(score, "UiText.size", 22, 0.08, plays: 2, yoyo: true);
        });
        Events.On("lives", ShowLives);
        Events.On("language", () =>
        {
            ShowScore();
            ShowLives();
            ShowLevel();
        });
        Events.On("won", () => UI.Show("Banner"));
    }

    public override void OnUpdate(float dt)
    {
        if (Input.ActionPressed("pause")) SetPaused(!Game.Paused());
    }

    public void Resume() => SetPaused(false);

    public void OpenSettings()
    {
        if (!Scene.IsLoaded("Scenes/Settings.scene")) Scene.LoadAdditive("Scenes/Settings.scene");
    }

    public void QuitToMenu()
    {
        Game.Resume();
        Engine.Print($"game: back to the menu at frame {Game.Frame()}");
        Scene.Load("Scenes/Menu.scene");
    }
}
