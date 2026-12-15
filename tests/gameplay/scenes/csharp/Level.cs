// Scenes parity (tests/gameplay/scenes): the same as Level.lua and Level.cpp. On each level's object.
using Ayana;

public class Level : Behaviour
{
    public override void OnStart()
    {
        Engine.Print($"parity: {Name} starts at frame {Game.Frame()} keep {(Entity.KeepOnLoad ? "true" : "false")}");
        string name = Name;
        Timers.Frames(4, () => Engine.Print($"parity: {name} timer at frame {Game.Frame()}"));
    }

    public override void OnSceneLoaded(string path) => Engine.Print($"parity: {Name} sees {path}");

    public override void OnDestroy() => Engine.Print($"parity: {Name} destroyed at frame {Game.Frame()}");
}
