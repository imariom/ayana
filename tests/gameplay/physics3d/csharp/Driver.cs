// 3D physics parity (tests/gameplay/physics3d): the same as Driver.lua and Driver.cpp. Bodies step at 1/60 s; numbers are x100.
using Ayana;
using System;
using System.Linq;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string V(Vector3 p) => $"({R(p.X)},{R(p.Y)},{R(p.Z)})";
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    static Vector3 Vec(float x, float y, float z) => new(x, y, z);

    Entity ball, crate, floor;

    public override void OnStart()
    {
        ball = Scene.Find("Ball")!.Value;
        crate = Scene.Find("Crate")!.Value;
        floor = Scene.Find("Floor")!.Value;
        Engine.Print($"parity: masses {R(ball.Mass)} {R(crate.Mass)} {floor.Mass}, gravity {V(Physics.Gravity3d())}");
        var hit = Physics.Raycast3d(Vec(0, 10, 0), Vec(0, -10, 0), ball)!.Value;
        Engine.Print($"parity: ray down past the ball hits {hit.Entity.Name} at {V(hit.Point)}, normal {V(hit.Normal)}");
        Engine.Print($"parity: with triggers {Physics.Raycast3d(Vec(0, 10, 0), Vec(0, -10, 0), ball, -1, true)!.Value.Entity.Name}, nothing up there {B(Physics.Raycast3d(Vec(0, 10, 0), Vec(0, 20, 0)) == null)}");
        var fat = Physics.CastSphere(Vec(-10, 0.6f, 0), Vec(10, 0.6f, 0), 0.5f)!.Value;
        Engine.Print($"parity: sphere cast hits {fat.Entity.Name}, fraction {R(fat.Fraction)}");
        Engine.Print($"parity: near the crate {Physics.OverlapSphere(Vec(4, 1, 0), 0.4f).Count()}, in a box {Physics.OverlapBox3d(Vec(2, 1, 0), Vec(6, 1, 1), Vec(0, 0, 0), crate).Count()}");
        Engine.Print($"parity: force on the floor fails {B(Fails(() => floor.ApplyForce(Vec(1, 0, 0))))}, radius 0 fails {B(Fails(() => Physics.CastSphere(Vec(0, 0, 0), Vec(1, 0, 0), 0)))}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 90)
        {
            var c = ball.ContactWith(floor)!.Value;
            Engine.Print($"parity: frame 90 ball at {V(ball.Position)}, contacts {ball.ContactCount()}, normal {V(c.Normal)}");
            crate.ApplyImpulse(Vec(2, 3, 0));
            Engine.Print($"parity: crate pushed to {V(crate.Velocity)}");
            crate.AngularVelocity3d = Vec(0, 90, 0);
            Engine.Print($"parity: crate turning {V(crate.AngularVelocity3d)}");
            Physics.SetGravity3d(Vec(0, 0, 0));
            ball.Velocity = Vec(0, 1, 0);
        }
        if (f == 150)
        {
            Engine.Print($"parity: frame 150 ball y {R(ball.Position.Y)}, crate turned {Math.Floor(crate.Rotation3d.Y / 10 + 0.5) * 10}, gravity {V(Physics.Gravity3d())}");
            Game.Quit();
        }
    }

    public override void OnFixedUpdate(float dt)
    {
        if (Game.Frame() > 120) ball.ApplyTorque3d(Vec(0, 0, 0.1f));
    }
}
