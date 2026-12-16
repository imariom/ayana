// 3D character parity (tests/gameplay/characters3d): the same as Driver.lua and Driver.cpp. Numbers are x10.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 10 + 0.5);
    static string V(Vector3 p) => $"({R(p.X)},{R(p.Y)},{R(p.Z)})";
    static string B(bool b) => b ? "true" : "false";
    Entity hero, rider, lift;

    static string State(Entity e)
    {
        var c = e.CharacterController3D!.Value;
        return $"{e.Name} at {V(e.Position)} moving {V(e.Velocity)} ground {B(c.OnGround)} {(c.Ground.Exists ? c.Ground.Name : "-")} wall {B(c.OnWall)}";
    }

    public override void OnStart()
    {
        hero = Scene.Find("Hero")!.Value;
        rider = Scene.Find("Rider")!.Value;
        lift = Scene.Find("Lift")!.Value;
        Engine.Print($"parity: start {State(hero)}");
    }

    public override void OnFixedUpdate(float dt)
    {
        var f = Game.Frame();
        if (f < 30) return;
        hero.Velocity = new Vector3(f < 210 ? 3 : 0, hero.Velocity.Y, 0);
        lift.Position += new Vector3(0, f < 90 ? 0.02f : 0, 0.01f);
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        hero.Rotation3d = new Vector3(0, f * 3, 0);
        if (f == 29 || f == 60 || f == 200) Engine.Print($"parity: frame {f} {State(hero)}");
        if (f == 100) Engine.Print($"parity: frame 100 {State(rider)}");
        if (f == 220) hero.Velocity = new Vector3(0, 5, 0);
        if (f == 235) Engine.Print($"parity: jumping {B(hero.Position.Y > 1.6f)} {B(hero.CharacterController3D!.Value.OnGround)}");
        if (f == 290)
        {
            Engine.Print($"parity: landed {State(hero)}, turned {R(hero.Rotation3d.Y)}");
            Game.Quit();
        }
    }
}
