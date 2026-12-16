// Preload parity (tests/gameplay/preload): the same as Manager.lua and Manager.cpp.
using Ayana;
using System;

public class Manager : Behaviour
{
    const string Level = "Scenes/Level2.scene";

    public override void OnStart()
    {
        Entity.KeepOnLoad = true;
        Engine.Print($"parity: before {Assets.Progress(Level)}");
        bool failed = false;
        try { Assets.Preload("Scenes/Missing.scene"); }
        catch (Exception) { failed = true; }
        Engine.Print($"parity: a missing scene fails {(failed ? "true" : "false")}, progress {Assets.Progress("Scenes/Missing.scene")}");
        Assets.Preload(Level);
    }

    public override void OnUpdate(float dt)
    {
        if (Scene.Current() != Level && Assets.Progress(Level) >= 1)
        {
            Engine.Print($"parity: ready at frame {Game.Frame()}");
            Scene.Load(Level);
        }
        if (Game.Frame() == 5) Game.Quit();
    }

    public override void OnSceneLoaded(string path) =>
        Engine.Print($"parity: sees {path} at frame {Game.Frame()}");
}
