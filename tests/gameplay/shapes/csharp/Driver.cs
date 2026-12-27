// Shapes parity (tests/gameplay/shapes): the same as Driver.lua and Driver.cpp. The track starts at x 10 and is scaled 2: from
// (10, 0) to (16, 0), then up to (16, 8).
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static string P(Vector3 v) => $"({R(v.X)},{R(v.Y)})";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity track, ring, ground, ball;

    public override void OnStart()
    {
        track = Scene.Find("Track")!.Value;
        ring = Scene.Find("Ring")!.Value;
        ground = Scene.Find("Ground")!.Value;
        ball = Scene.Find("Ball")!.Value;
        Engine.Print($"parity: length x100 {R(track.PathLength())}, at 9 {P(track.PathPosition(9))} going {P(track.PathDirection(9))}, past the end {P(track.PathPosition(99))}, before the start {P(track.PathPosition(-5))}");
        Engine.Print($"parity: nearest to (12,-3) x100 {R(track.PathNearest(new Vector3(12, -3, 0)))}, to (20,5) x100 {R(track.PathNearest(new Vector3(20, 5, 0)))}");
        Engine.Print($"parity: around a rectangle x100 {R(ring.PathLength())}, at 5 {P(ring.PathPosition(5))}, once round and 5 {P(ring.PathPosition(17))}");
        track.AddPathPoint(new Vector3(10, 8, 0));
        Engine.Print($"parity: points {track.PathPoints()}, the last {P(track.PathPoint(4))}, length x100 {R(track.PathLength())}");
        track.SetPathPoint(2, new Vector3(20, 0, 0));
        track.RemovePathPoint(3);
        Engine.Print($"parity: points {track.PathPoints()}, the second {P(track.PathPoint(2))}, the third {P(track.PathPoint(3))}");
        Engine.Print($"parity: point 0 fails {B(Fails(() => track.PathPoint(0)))}, point 4 fails {B(Fails(() => track.SetPathPoint(4, Vector3.Zero)))}, a rectangle's points fail {B(Fails(() => ring.PathPoints()))}, no shape fails {B(Fails(() => Entity.PathLength()))}");
        track.ClearPath();
        Engine.Print($"parity: cleared {track.PathPoints()}, its length fails {B(Fails(() => track.PathLength()))}");
        track.AddPathPoint(Vector3.Zero, true);
        track.AddPathPoint(new Vector3(4, 4, 0), true);
        track.AddPathPoint(new Vector3(8, 0, 0), true);
        Engine.Print($"parity: a curve is longer than its corners {B(track.PathLength() > 11.32)}, at its middle going {P(track.PathDirection(track.PathLength() / 2))}");
        if (ring.Shape2D is Shape2D shape) shape.Rounding = 0.5f;
        Engine.Print($"parity: rounded corners make it shorter, x100 {R(ring.PathLength())}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 60)
        {
            Engine.Print($"parity: frame 60 ball on the ground at y x100 {R(ball.Position.Y)}");
            ground.SetPathPoint(3, new Vector3(4, 3, 0));
            ground.SetPathPoint(4, new Vector3(-4, 3, 0));
            ball.Position = new Vector3(0, 5, 0);
        }
        if (f == 140)
        {
            Engine.Print($"parity: frame 140 the ground rose, ball at y x100 {R(ball.Position.Y)}");
            Game.Quit();
        }
    }
}
