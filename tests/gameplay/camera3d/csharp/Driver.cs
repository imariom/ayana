// 3D camera parity (tests/gameplay/camera3d): the same as Driver.lua and Driver.cpp. The screen is the headless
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
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    static string Ray(float x, float y)
    {
        var hit = Camera.ScreenRay(new Vector2(x, y));
        return $"{V(hit.Origin)} to {V(hit.Direction)}";
    }
    static string At(float x, float y, float z) => Px(Camera.WorldToScreen(new Vector3(x, y, z)));

    public override void OnStart()
    {
        Engine.Print($"parity: {Camera.Main()!.Value.Name}: middle {Ray(960, 540)}, corner {Ray(0, 0)}");
        Engine.Print($"parity: origin at {At(0, 0, 0)}, (2,1) at {At(2, 1, 0)}, behind {At(0, 0, 20)}");
        var hit = Camera.ScreenRay(new Vector2(1500, 200));
        Engine.Print($"parity: and back {Px(Camera.WorldToScreen(hit.Origin + hit.Direction * 7))}");
        var main = Camera.Main()!.Value;
        main.Rotation = 90;
        Engine.Print($"parity: on its side, (1,0) at {At(1, 0, 0)}, right of the middle {Ray(1500, 540)}");
        main.Rotation = 0;
        Camera.SetZoom(2);
        Engine.Print($"parity: zoom 2, (1,0) at {At(1, 0, 0)}");
        Camera.SetZoom(1);
        Camera.SetMain(Scene.Find("Flat Camera"));
        Engine.Print($"parity: {Camera.Main()!.Value.Name}: middle {Ray(960, 540)}, corner {Ray(0, 0)}");
        Engine.Print($"parity: (11,1) at {At(11, 1, -5)}, further off {At(11, 1, -50)}, behind {At(11, 1, 5)}");
        var lens = Camera.Main()!.Value.CameraComponent!.Value;
        lens.Enabled = false;
        Camera.SetMain(null);
        lens = Camera.Main()!.Value.CameraComponent!.Value;
        lens.Enabled = false;
        Engine.Print($"parity: without one it fails {B(Fails(() => Camera.ScreenRay(new Vector2(0, 0))))}");
        Game.Quit();
    }
}
