// 3D rotation parity (tests/gameplay/rotation3d): the same as Driver.lua and Driver.cpp. Numbers are printed x10.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 10 + 0.5);
    static string V(Vector3 p) => $"({R(p.X)},{R(p.Y)},{R(p.Z)})";
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity ship, body;

    public override void OnStart()
    {
        ship = Scene.Find("Ship")!.Value;
        body = Scene.Find("Body")!.Value;
        Engine.Print($"parity: start {V(ship.Rotation3d)} forward {V(ship.Forward)} right {V(ship.Right)} up {V(ship.Up)}");
        ship.Rotation3d = new Vector3(20, 40, 10);
        Engine.Print($"parity: set {V(ship.Rotation3d)} rotation {R(ship.Rotation)}");
        ship.Rotation = 70;
        Engine.Print($"parity: Z alone {V(ship.Rotation3d)} rotation {R(ship.Rotation)} forward {V(ship.Forward)} right {V(ship.Right)} up {V(ship.Up)}");
        ship.Rotation3d = new Vector3(90, 0, 0);
        ship.Rotation = 45;
        ship.Rotation = 45;
        Engine.Print($"parity: lying flat {V(ship.Rotation3d)}");
        ship.LookAt(new Vector3(10, 0, 0));
        Engine.Print($"parity: at +X {V(ship.Rotation3d)} forward {V(ship.Forward)} up {V(ship.Up)}");
        ship.LookAt(new Vector3(3, 4, -12));
        Engine.Print($"parity: at a point {V(ship.Rotation3d)} forward {V(ship.Forward)}");
        ship.LookAt(new Vector3(0, -5, 0));
        Engine.Print($"parity: straight down forward {V(ship.Forward)} up {V(ship.Up)}");
        ship.LookAt(new Vector3(0, 0, -5), new Vector3(1, 0, 0));
        Engine.Print($"parity: its top to +X {V(ship.Rotation3d)} up {V(ship.Up)}");
        ship.LookAt(ship.Position);
        Engine.Print($"parity: at itself {V(ship.Rotation3d)}, no up fails {B(Fails(() => ship.LookAt(new Vector3(1, 0, 0), Vector3.Zero)))}");

        var turret = Scene.Find("Turret")!.Value;
        var gun = Scene.Find("Gun")!.Value;
        gun.SetParent(turret);
        gun.Rotation3d = new Vector3(30, 0, 0);
        Engine.Print($"parity: under a turned parent {V(gun.Rotation3d)} forward {V(gun.Forward)}");
        gun.LookAt(new Vector3(5, 1, 9));
        Engine.Print($"parity: it looks at +Z, forward {V(gun.Forward)} up {V(gun.Up)}");
        turret.Rotation3d = Vector3.Zero;
        Engine.Print($"parity: its parent turned back, forward {V(gun.Forward)}");

        body.Rotation3d = new Vector3(30, -50, 10);
        body.AngularVelocity = 90;
    }

    public override void OnUpdate(float dt)
    {
        if (Game.Frame() == 60)
        {
            var a = body.Rotation3d;
            Engine.Print($"parity: the body keeps x {R(a.X)} y {R(a.Y)} and turned {B(a.Z > 80 && a.Z < 120)}");
            Game.Quit();
        }
    }
}
