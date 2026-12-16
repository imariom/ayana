// Character Controller 2D parity (tests/gameplay/characters): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";

    static void Show(string label, Entity e)
    {
        var c = e.CharacterController2D!.Value;
        var on = c.OnGround ? c.Ground.Name : "nothing";
        Engine.Print($"parity: {label} at x100 ({R(e.Position.X)},{R(e.Position.Y)}) on {on}, normal x100 ({R(c.GroundNormal.X)},{R(c.GroundNormal.Y)}), wall {c.OnWall}, speed x100 ({R(e.Velocity.X)},{R(e.Velocity.Y)})");
    }

    Entity hero, rider, lift, swimmer;
    float offset;

    public override void OnStart()
    {
        hero = Scene.Find("Hero")!.Value; rider = Scene.Find("Rider")!.Value;
        lift = Scene.Find("Lift")!.Value; swimmer = Scene.Find("Swimmer")!.Value;
        lift.Velocity = new Vector3(2, 0, 0);
        var c = hero.CharacterController2D!.Value;
        Engine.Print($"parity: max slope {(long)c.MaxSlope}, step x100 {R(c.StepHeight)}, on ground {B(c.OnGround)}");
    }

    public override void OnFixedUpdate(float dt)
    {
        hero.Velocity = new Vector3(5, hero.Velocity.Y, 0);
        var s = swimmer.CharacterController2D!.Value;
        s.Velocity = new Vector2(2, 1);
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 40)
        {
            Show("hero walking", hero);
            Show("rider", rider);
            offset = rider.Position.X - lift.Position.X;
        }
        if (f == 60) Show("hero on the step", hero);
        if (f == 110) Show("hero on the slope", hero);
        if (f == 120)
        {
            Engine.Print($"parity: rider rode along {B(Math.Abs(rider.Position.X - lift.Position.X - offset) < 0.01f)}");
            var c = rider.CharacterController2D!.Value;
            c.FallThrough = true;
        }
        if (f == 200)
        {
            Show("hero at the wall", hero);
            Show("rider dropped", rider);
            Show("swimmer", swimmer);
            hero.Velocity = new Vector3(0, 8, 0);
        }
        if (f == 210) Engine.Print($"parity: hero jumped {B(hero.Position.Y > 1)} {B(hero.CharacterController2D!.Value.OnGround)}");
        if (f == 290)
        {
            Show("hero landed", hero);
            Game.Quit();
        }
    }
}
