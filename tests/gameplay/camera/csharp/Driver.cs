// Camera and screen parity (tests/gameplay/camera): the same as Driver.lua and Driver.cpp. The screen is the headless
// 1920 x 1080; the main camera shows 11 units at 16 art pixels a unit, so 96 pixels a unit.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static string Px(Vector2 v) => $"({R(v.X)},{R(v.Y)})";
    static string N(float x) => x == Math.Floor(x) ? ((long)x).ToString() : x.ToString();
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    bool second;

    public override void OnStart()
    {
        second = Camera.Zoom() != 1;
        if (second)
        {
            Engine.Print($"parity: after the load zoom x10 {R(Camera.Zoom() * 10)}, main {Camera.Main()!.Value.Name}, fade x10 {R(Screen.FadeAlpha() * 10)}");
            return;
        }
        Engine.Print($"parity: main {Camera.Main()!.Value.Name}, screen {Px(Screen.Size())}, zoom {N(Camera.Zoom())}");
        Engine.Print($"parity: (1,0) at {Px(Camera.WorldToScreen(new Vector3(1, 0, 0)))}, (0,1) at {Px(Camera.WorldToScreen(new Vector3(0, 1, 0)))}");
        var w = Camera.ScreenToWorld(new Vector2(1056, 444));
        Engine.Print($"parity: (1056,444) is x100 ({R(w.X * 100)},{R(w.Y * 100)})");
        Camera.SetZoom(2);
        Engine.Print($"parity: zoom 2: (1,0) at {Px(Camera.WorldToScreen(new Vector3(1, 0, 0)))}, zoom 0 fails {B(Fails(() => Camera.SetZoom(0)))}");
        Camera.SetZoom(1);
        Camera.SetMain(Scene.Find("Close Camera"));
        Engine.Print($"parity: main {Camera.Main()!.Value.Name}, (10,0) at {Px(Camera.WorldToScreen(new Vector3(10, 0, 0)))}, (11,0) at {Px(Camera.WorldToScreen(new Vector3(11, 0, 0)))}");
        Engine.Print($"parity: a camera-less object fails {B(Fails(() => Camera.SetMain(Entity)))}");
        Camera.SetMain(null);
        Engine.Print($"parity: back to {Camera.Main()!.Value.Name}, fading {B(Screen.Fading())}, fade {N(Screen.FadeAlpha())}");
        Camera.Shake(0.5f, 1);
        Screen.Fade(1, 0.5f, new Vector3(1, 1, 1));
        Engine.Print($"parity: shaking {B(Camera.Shaking())}, fading {B(Screen.Fading())}");
    }

    public override void OnUpdate(float dt)
    {
        if (second)
        {
            Game.Quit();
            return;
        }
        var f = Game.Frame();
        if (f == 15) Engine.Print($"parity: frame 15 fade x10 {R(Screen.FadeAlpha() * 10)}, fading {B(Screen.Fading())}");
        if (f == 30)
        {
            var c = Camera.WorldToScreen(new Vector3(0, 0, 0));
            Engine.Print($"parity: frame 30 shaking {B(Camera.Shaking())}, origin moved {B(c.X != 960 || c.Y != 540)}, fade {N(Screen.FadeAlpha())}, fading {B(Screen.Fading())}");
        }
        if (f == 60)
        {
            Game.Pause();
            Screen.Fade(0, 0.5f);
            Engine.Print($"parity: paused at {R(Game.Time() * 60)}, fading back");
        }
        if (f == 75) Engine.Print($"parity: frame 75 paused {B(Game.Paused())}, fade x10 {R(Screen.FadeAlpha() * 10)}, game time {R(Game.Time() * 60)}");
        if (f == 95)
        {
            Game.Resume();
            Engine.Print($"parity: frame 95 fade {N(Screen.FadeAlpha())}, fading {B(Screen.Fading())}");
        }
        if (f == 100)
        {
            Engine.Print($"parity: frame 100 shaking {B(Camera.Shaking())}, origin at {Px(Camera.WorldToScreen(new Vector3(0, 0, 0)))}");
            Camera.SetZoom(1.5f);
            Camera.SetMain(Scene.Find("Close Camera"));
            Screen.Fade(1, 0);
            Scene.Load("Scenes/Main.scene");
        }
    }
}
