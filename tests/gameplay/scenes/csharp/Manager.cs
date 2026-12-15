// Scenes parity (tests/gameplay/scenes): the same as Manager.lua and Manager.cpp. Kept across loads.
using Ayana;
using System;

public class Manager : Behaviour
{
    static string Has(string name) => Scene.Find(name) != null ? "yes" : "no";
    static string Bool(bool b) => b ? "true" : "false";

    public override void OnStart()
    {
        Entity.KeepOnLoad = true;
        Engine.Print($"parity: manager starts in {Scene.Current()} keep {Bool(Entity.KeepOnLoad)} level1 {Has("Level1Thing")}");
        bool failed = false;
        try { Scene.Load("Scenes/Missing.scene"); }
        catch (Exception) { failed = true; }
        Engine.Print($"parity: loading a missing scene fails {Bool(failed)}, current {Scene.Current()}");
        Engine.Print($"parity: hud loaded {Bool(Scene.IsLoaded("Scenes/Hud.scene"))}, unload it {Bool(Scene.Unload("Scenes/Hud.scene"))}");
        Timers.Frames(11, () => Engine.Print($"parity: manager timer at frame {Game.Frame()} in {Scene.Current()}"));
    }

    public override void OnUpdate(float dt)
    {
        long f = Game.Frame();
        if (f == 3)
        {
            Scene.LoadAdditive("Scenes/Hud.scene");
            Engine.Print($"parity: frame 3 asks for the hud, loaded {Bool(Scene.IsLoaded("Scenes/Hud.scene"))} hud {Has("HudThing")}");
        }
        else if (f == 6)
        {
            Engine.Print($"parity: frame 6 unloads the hud {Bool(Scene.Unload("Scenes/Hud.scene"))}");
        }
        else if (f == 7)
        {
            Engine.Print($"parity: frame 7 hud {Has("HudThing")} loaded {Bool(Scene.IsLoaded("Scenes/Hud.scene"))}");
            Scene.LoadAdditive("Scenes/Hud.scene");
        }
        else if (f == 9)
        {
            Scene.Load("Scenes/Level2.scene");
            Engine.Print($"parity: frame 9 asks for level 2, current {Scene.Current()}");
        }
        else if (f == 12)
        {
            Scene.Load(Scene.Current());
        }
        else if (f == 16)
        {
            Game.Quit();
        }
    }

    public override void OnSceneLoaded(string path)
    {
        Engine.Print($"parity: manager sees {path} at frame {Game.Frame()}: current {Scene.Current()} level1 {Has("Level1Thing")} level2 {Has("Level2Thing")} hud {Has("HudThing")}");
    }
}
