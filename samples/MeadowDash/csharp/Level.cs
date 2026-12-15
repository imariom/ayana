// Level.cs: on each level's "Level" object (its tilemap). Starts the level, adds the HUD, and keeps the score:
// coins and slimes send events, this adds them up in GameState, which lasts from level to level. The same as
// Level.lua and Level.cpp.
using Ayana;
using System.Text.RegularExpressions;

public class Level : Behaviour
{
    public override void OnStart()
    {
        Match m = Regex.Match(Scene.Current(), @"Level(\d+)");
        GameState.Level = m.Success ? int.Parse(m.Groups[1].Value) : 1;
        Music.Play("Audio/music.wav", 1); // already playing from the last level: it carries on
        Screen.Fade(0, 0.4f);
        Scene.LoadAdditive("Scenes/Hud.scene");
        Events.On("points", points =>
        {
            GameState.Score += (int)points.AsNumber;
            Events.Emit("score", GameState.Score);
        });
        Engine.Print($"game: level {GameState.Level} starts at frame {Game.Frame()}, score {GameState.Score}, lives {GameState.Lives}");
    }
}
