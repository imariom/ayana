// 2D physics parity (tests/gameplay/physics): the same as Driver.lua and Driver.cpp. Bodies step at 1/60 s.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static string N(float x) => x == Math.Floor(x) ? ((long)x).ToString() : x.ToString();
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity ball, ground, spinner, door, weight, spring, breaker;
    bool landed;
    float highest = -1;

    public override void OnStart()
    {
        ball = Scene.Find("Ball")!.Value; ground = Scene.Find("Ground")!.Value; spinner = Scene.Find("Spinner")!.Value;
        door = Scene.Find("Door")!.Value; weight = Scene.Find("Weight")!.Value; spring = Scene.Find("Spring")!.Value;
        breaker = Scene.Find("Breaker")!.Value;
        Engine.Print($"parity: ball mass x100 {R(ball.Mass)}, ground mass {N(ground.Mass)}, joints on {B(door.Joint2D!.Value.Enabled)} {B(breaker.Joint2D!.Value.Enabled)}");
        var down = Physics.CastCircle(new Vector3(0, 8, 0), new Vector3(0, -2, 0), 0.25f)!.Value;
        Engine.Print($"parity: circle cast down hits {down.Entity.Name} at y x100 {R(down.Point.Y)}, normal y {R(down.Normal.Y)}");
        var across = Physics.CastBox(new Vector3(20, 3, 0), new Vector3(-20, 3, 0), new Vector2(0.5f, 0.5f))!.Value;
        Engine.Print($"parity: box cast left hits {across.Entity.Name}, fraction x100 {R(across.Fraction)}");
        Engine.Print($"parity: nothing there {B(Physics.CastCircle(new Vector3(30, 30, 0), new Vector3(31, 30, 0), 0.5f) == null)}, radius 0 fails {B(Fails(() => Physics.CastCircle(new Vector3(0, 0, 0), new Vector3(1, 0, 0), 0)))}");
        Engine.Print($"parity: force on the ground fails {B(Fails(() => ground.ApplyForce(new Vector3(1, 0, 0))))}, no contacts yet {ball.ContactCount()}");
        spinner.ApplyAngularImpulse(0.5f);
    }

    public override void OnFixedUpdate(float dt) => spinner.ApplyTorque(0.1f); // keeps pushing

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        var c = ball.ContactWith(ground);
        if (c is Contact2D hit && !landed)
        {
            landed = true;
            Engine.Print($"parity: ball landed by frame {f}, at x100 ({R(hit.Point.X)},{R(hit.Point.Y)}), normal ({R(hit.Normal.X)},{R(hit.Normal.Y)}), count {ball.ContactCount()}, other {ball.Contact(1)!.Value.Entity.Name}");
        }
        if (landed && f < 150) highest = Math.Max(highest, ball.Position.Y);
        if (f == 2) Engine.Print($"parity: frame 2 breaker joint {B(breaker.Joint2D!.Value.Enabled)}");
        if (f == 60)
        {
            Engine.Print($"parity: frame 60 door angle {(long)Math.Floor(door.JointAngle())}, spinner turning {B(spinner.AngularVelocity > 0)}");
            Engine.Print($"parity: rope length x100 {R(weight.JointLength())}, spring length x100 {R(spring.JointLength())}, weight y x100 {R(weight.Position.Y)}");
            spinner.AngularVelocity = 0;
            Engine.Print($"parity: spinner stopped {N(spinner.AngularVelocity)}");
        }
        if (f == 150)
        {
            Engine.Print($"parity: bounced back up {B(highest > 1)}, breaker fell {B(breaker.Position.Y < 2)}");
            Game.Quit();
        }
    }
}
