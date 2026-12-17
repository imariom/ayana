// 3D navigation parity (tests/gameplay/path3d): the same as Driver.lua and Driver.cpp. A wall stands at x 0 from z -10 to 6.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 2 + 0.5);
    static string P(Vector3 v) => $"({R(v.X)},{R(v.Z)})";
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity map, walker, hero, stopper;
    bool walkerDone, heroDone;

    public override void OnStart()
    {
        map = Scene.Find("Map")!.Value; walker = Scene.Find("Walker")!.Value;
        hero = Scene.Find("Hero")!.Value; stopper = Scene.Find("Stopper")!.Value;
        var way = Pathfinding.Find(map, new Vector3(-5, 0, 0), new Vector3(5, 0, 0))!;
        Engine.Print($"parity: round the wall {way.Length} points, last x2 {P(way[^1])}; in the open {Pathfinding.Find(map, new Vector3(-5, 0, 0), new Vector3(-5, 0, 5))!.Length}");
        Engine.Print($"parity: to the island {B(Pathfinding.Find(map, new Vector3(5, 0, 0), new Vector3(15, 0, 0)) == null)}");
        Engine.Print($"parity: no mesh fails {B(Fails(() => Pathfinding.Find(Entity, new Vector3(0, 0, 0), new Vector3(1, 0, 1))))}, speed 0 fails {B(Fails(() => walker.WalkTo(map, new Vector3(5, 0, 0), 0)))}");
        Engine.Print($"parity: walk to the island {B(walker.WalkTo(map, new Vector3(15, 0, 0), 4))}, walking {B(walker.Walking())}");
        Engine.Print($"parity: walker goes {B(walker.WalkTo(map, new Vector3(4, 0, 4), 4))}, hero goes {B(hero.WalkTo(map, new Vector3(5, 0, 8), 3))}, stopper goes {B(stopper.WalkTo(map, new Vector3(-8, 0, 8), 2))}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 60)
        {
            stopper.StopWalking();
            Engine.Print($"parity: stopper on its way {B(stopper.Position.Z > -7.5f)}, walking {B(stopper.Walking())}");
        }
        if (f == 90) Engine.Print($"parity: stopper still {B(stopper.Position.Z < -5.5f)}");
        if (!walkerDone && !walker.Walking())
        {
            walkerDone = true;
            Engine.Print($"parity: walker arrived at x2 {P(walker.Position)}");
        }
        if (!heroDone && !hero.Walking())
        {
            heroDone = true;
            Engine.Print($"parity: hero arrived at x2 {P(hero.Position)}, still {R(hero.CharacterController3D!.Value.Velocity.X)}");
        }
        if (walkerDone && heroDone && f > 90) Game.Quit();
    }
}
