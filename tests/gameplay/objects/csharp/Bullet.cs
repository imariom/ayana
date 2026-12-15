// Objects parity (tests/gameplay/objects): the same as Bullet.lua and Bullet.cpp. On the prefab and the template.
using Ayana;

public class Bullet : Behaviour
{
    public override void OnEnable() => Engine.Print($"parity: {Name} on at frame {Game.Frame()}");
    public override void OnStart() => Engine.Print($"parity: {Name} starts at frame {Game.Frame()}");
    public override void OnDisable() => Engine.Print($"parity: {Name} off at frame {Game.Frame()}");
    public override void OnDestroy() => Engine.Print($"parity: {Name} destroyed at frame {Game.Frame()}");
}
