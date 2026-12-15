// Raw input parity (tests/gameplay/input): the same as Driver.lua and Driver.cpp. case.json injects the keys,
// mouse, wheel and two gamepads; this prints what scripts see, on each edge.
using Ayana;
using System;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    bool shiftSeen;
    bool stickSeen;

    public override void OnStart()
    {
        Engine.Print($"parity: pads {Input.PadCount()}, pad 1 {B(Input.PadConnected(1))}, cursor visible {B(Input.CursorVisible())}, locked {B(Input.CursorLocked())}");
        Input.SetCursorVisible(false);
        Input.SetCursorLocked(true);
        Engine.Print($"parity: after set visible {B(Input.CursorVisible())}, locked {B(Input.CursorLocked())}");
        Input.SetCursorVisible(true);
        Input.SetCursorLocked(false);
        Engine.Print($"parity: names f12 {B(Input.Down("f12"))}, kp_enter {B(Input.Down("kp_enter"))}, page_up {B(Input.Down("page_up"))}, Left_Ctrl {B(Input.Down("Left_Ctrl"))}");
        Engine.Print($"parity: unknown key fails {B(Fails(() => Input.Down("f13")))}, mouse button fails {B(Fails(() => Input.MouseDown("side")))}");
        Engine.Print($"parity: pad 5 fails {B(Fails(() => Input.PadDown("a", 5)))}, pad button fails {B(Fails(() => Input.PadDown("z")))}");
        Engine.Print($"parity: axis fails {B(Fails(() => Input.PadAxis("left_z")))}, stick fails {B(Fails(() => Input.PadStick("middle")))}");
    }

    public override void OnUpdate(float dt)
    {
        if (Input.Pressed("space"))
            Engine.Print($"parity: space pressed, down {B(Input.Down("space"))}, any {B(Input.AnyPressed())}");
        if (Input.Released("space"))
            Engine.Print($"parity: space released, down {B(Input.Down("space"))}");
        if (Input.Down("shift") && !shiftSeen)
        {
            shiftSeen = true;
            Engine.Print($"parity: shift down, left_shift {B(Input.Down("left_shift"))}, right_shift {B(Input.Down("right_shift"))}");
        }
        var d = Input.MouseDelta();
        if (d.X != 0 || d.Y != 0)
        {
            var p = Input.MousePosition();
            var w = Input.MouseWorld();
            Engine.Print($"parity: mouse at ({R(p.X)},{R(p.Y)}), delta ({R(d.X)},{R(d.Y)}), world x100 ({R(w.X * 100)},{R(w.Y * 100)})");
        }
        if (Input.MousePressed("left"))
            Engine.Print($"parity: mouse left pressed, down {B(Input.MouseDown("left"))}, right {B(Input.MouseDown("right"))}, any {B(Input.AnyPressed())}");
        if (Input.MouseReleased("left"))
            Engine.Print($"parity: mouse left released, down {B(Input.MouseDown("left"))}");
        var wh = Input.Wheel();
        if (wh.X != 0 || wh.Y != 0)
            Engine.Print($"parity: wheel ({R(wh.X)},{R(wh.Y)})");
        if (Input.PadPressed("a"))
        {
            Engine.Print($"parity: pad a pressed, any {B(Input.PadPressed("a"))}, pad 1 {B(Input.PadPressed("a", 1))}, pad 2 {B(Input.PadPressed("a", 2))}, down {B(Input.PadDown("a"))}");
            Engine.Print($"parity: pads {Input.PadCount()}, connected 1 {B(Input.PadConnected(1))}, 2 {B(Input.PadConnected(2))}, 3 {B(Input.PadConnected(3))}");
            Engine.Print($"parity: rumble with no rumble support {B(Input.Rumble(0.5f, 1, 0.2f))}");
        }
        if (Input.PadPressed("b"))
            Engine.Print($"parity: pad b pressed, pad 1 {B(Input.PadPressed("b", 1))}, pad 2 {B(Input.PadPressed("b", 2))}");
        if (Input.PadReleased("a", 1))
            Engine.Print($"parity: pad a released, down {B(Input.PadDown("a"))}");
        if (Input.PadReleased("b"))
            Engine.Print($"parity: pad b released, pad 2 {B(Input.PadReleased("b", 2))}");
        if (!stickSeen && Input.PadAxis("left_x") != 0)
        {
            stickSeen = true;
            var s1 = Input.PadStick("left", 1);
            var s2 = Input.PadStick("left", 2);
            var sa = Input.PadStick("left");
            var sr = Input.PadStick("right");
            Engine.Print($"parity: left_x x10 any {R(Input.PadAxis("left_x") * 10)}, pad 1 {R(Input.PadAxis("left_x", 1) * 10)}, pad 2 {R(Input.PadAxis("left_x", 2) * 10)}");
            Engine.Print($"parity: stick x10 pad 1 ({R(s1.X * 10)},{R(s1.Y * 10)}), pad 2 ({R(s2.X * 10)},{R(s2.Y * 10)}), any ({R(sa.X * 10)},{R(sa.Y * 10)}), right ({R(sr.X * 10)},{R(sr.Y * 10)})");
        }
        if (stickSeen && Input.PadAxis("left_x", 1) == 0 && Input.PadAxis("left_y", 2) == 0)
        {
            stickSeen = false;
            Engine.Print($"parity: sticks back, stick pad 1 x10 {R(Input.PadStick("left", 1).X * 10)}");
            Game.Quit();
        }
    }
}
