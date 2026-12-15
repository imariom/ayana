// Scenes parity (tests/gameplay/scenes): the same as Hud.lua and Hud.cpp. In the additive scene.
using Ayana;

public class Hud : Behaviour
{
    public override void OnStart() => Engine.Print($"parity: {Name} starts at frame {Game.Frame()} in {Scene.Current()}");

    public override void OnSceneLoaded(string path) => Engine.Print($"parity: {Name} sees {path}");

    public override void OnDestroy() => Engine.Print($"parity: {Name} destroyed at frame {Game.Frame()}");
}
