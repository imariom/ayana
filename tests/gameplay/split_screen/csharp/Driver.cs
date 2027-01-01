// Split screen parity (tests/gameplay/split_screen): the same as Driver.lua and Driver.cpp. The screen is the headless
// 1920 x 1080. Positions are printed x100, pixels as they are.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static string V(Vector3 p) => $"({R(p.X * 100)},{R(p.Y * 100)},{R(p.Z * 100)})";
    static string Px(Vector2 p) => $"({R(p.X)},{R(p.Y)})";
    static string At(float x, float y) => Camera.At(new Vector2(x, y))!.Value.Name;
    static ScreenRay Ray(float x, float y) => Camera.ScreenRay(new Vector2(x, y));
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    public override void OnStart()
    {
        Entity left = Scene.Find("Main Camera")!.Value, right = Scene.Find("Flat Camera")!.Value;
        var a = left.CameraComponent!.Value;
        var c = right.CameraComponent!.Value;
        Engine.Print($"parity: one camera: {At(100, 540)}, {At(1800, 540)}");
        a.ScreenSize = new Vector2(0.5f, 1);
        c.ScreenPosition = new Vector2(0.5f, 0);
        c.ScreenSize = new Vector2(0.5f, 1);
        Engine.Print($"parity: two: {At(100, 540)}, {At(959, 540)}, {At(960, 540)}, main {Camera.Main()!.Value.Name}");
        Engine.Print($"parity: middles {V(Ray(480, 540).Direction)}, {V(Ray(1440, 540).Origin)}, corner {V(Ray(960, 0).Origin)}");
        Engine.Print($"parity: main (0,0) at {Px(Camera.WorldToScreen(Vector3.Zero))}, right (10,0) at {Px(Camera.WorldToScreen(new Vector3(10, 0, -5), right))}, outside {Px(Camera.WorldToScreen(new Vector3(0, 0, -5), right))}");
        var hit = Ray(700, 200);
        Engine.Print($"parity: and back {Px(Camera.WorldToScreen(hit.Origin + hit.Direction * 7, left))}");
        a.ScreenSize = Vector2.One;
        Engine.Print($"parity: one over the other: {At(959, 540)}, {At(960, 540)}, main (0,0) at {Px(Camera.WorldToScreen(Vector3.Zero))}");
        Engine.Print($"parity: no camera fails {B(Fails(() => Camera.WorldToScreen(Vector3.Zero, Entity)))}");
        a.Enabled = false;
        c.Mode = Mode.Orthographic2D;
        c.ScreenPosition = Vector2.Zero;
        c.ScreenSize = Vector2.One;
        c.Resolution = new Vector2(300, 200);
        Engine.Print($"parity: 300 x 200 in the middle: (10,0) at {Px(Camera.WorldToScreen(new Vector3(10, 0, 0)))}, (11,1) at {Px(Camera.WorldToScreen(new Vector3(11, 1, 0)))}, corner {V(Camera.ScreenToWorld(new Vector2(210, 40)))}");
        Game.Quit();
    }
}
