// Pathfinding parity (tests/gameplay/path): the same as Driver.lua and Driver.cpp. A wall of solid tiles stands at
// x 5 from y -3 to 3; the walkers go from the left of it to the right.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 10 + 0.5);
    static string P(Vector3 v) => $"({R(v.X)},{R(v.Y)})";
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity map, walker, runner, stopper;
    bool walkerDone, runnerDone;

    public override void OnStart()
    {
        map = Scene.Find("Map")!.Value; walker = Scene.Find("Walker")!.Value;
        runner = Scene.Find("Runner")!.Value; stopper = Scene.Find("Stopper")!.Value;
        var way = Pathfinding.Find(map, new Vector3(0.5f, 0.5f, 0), new Vector3(9.5f, 0.5f, 0))!;
        var straight = Pathfinding.Find(map, new Vector3(0.5f, 0.5f, 0), new Vector3(9.5f, 0.5f, 0), false)!;
        Engine.Print($"parity: diagonal path {way.Length} points, first x10 {P(way[0])}, last x10 {P(way[^1])}; without diagonals {straight.Length}");
        Engine.Print($"parity: into the wall {B(Pathfinding.Find(map, new Vector3(0.5f, 0.5f, 0), new Vector3(5.5f, 0.5f, 0)) == null)}, same cell {Pathfinding.Find(map, new Vector3(0.2f, 0.2f, 0), new Vector3(0.8f, 0.8f, 0))!.Length}");
        Engine.Print($"parity: no tilemap fails {B(Fails(() => Pathfinding.Find(Entity, new Vector3(0, 0, 0), new Vector3(1, 1, 0))))}, speed 0 fails {B(Fails(() => walker.WalkTo(map, new Vector3(9.5f, 0.5f, 0), 0)))}");
        Engine.Print($"parity: walk into the wall {B(walker.WalkTo(map, new Vector3(5.5f, 0.5f, 0), 4))}, walking {B(walker.Walking())}");
        Engine.Print($"parity: walker goes {B(walker.WalkTo(map, new Vector3(9.5f, 0.5f, 0), 4))}, runner goes {B(runner.WalkTo(map, new Vector3(9.5f, 2.5f, 0), 3))}, stopper goes {B(stopper.WalkTo(map, new Vector3(9.5f, -2.5f, 0), 2))}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 30)
        {
            stopper.StopWalking();
            Engine.Print($"parity: frame 30 stopper stopped at x10 {P(stopper.Position)}, walking {B(stopper.Walking())}");
        }
        if (f == 31) Engine.Print($"parity: frame 31 stopper still at x10 {P(stopper.Position)}");
        if (!walkerDone && !walker.Walking())
        {
            walkerDone = true;
            Engine.Print($"parity: walker arrived by frame {f} at x10 {P(walker.Position)}");
        }
        if (!runnerDone && !runner.Walking())
        {
            runnerDone = true;
            Engine.Print($"parity: runner arrived by frame {f} near x10 {P(runner.Position)}, still {R(runner.Velocity.X)} {R(runner.Velocity.Y)}");
        }
        if (walkerDone && runnerDone) Game.Quit();
    }
}
