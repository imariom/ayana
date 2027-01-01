// Players parity (tests/gameplay/players): the same as Driver.lua and Driver.cpp. Prints whenever who moves, or how, changes.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string V(Vector2 p) => $"({R(p.X)},{R(p.Y)})";
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    string last = "";
    int frames;

    public override void OnStart()
    {
        Engine.Print($"parity: at first '{Input.Devices(1)}', '{Input.Devices(2)}', '{Input.Devices(4)}'");
        Engine.Print($"parity: player 5 fails {B(Fails(() => Input.ActionDown("jump", 5)))}, 0 fails {B(Fails(() => Input.Devices(0)))}, a wheel fails {B(Fails(() => Input.SetDevices(1, "wheel")))}");
    }

    public override void OnUpdate(float dt)
    {
        ++frames;
        string now = $"1 {V(Input.ActionVector("move", 1))} 2 {V(Input.ActionVector("move", 2))} anyone {V(Input.ActionVector("move"))} sideways {R(Input.Axis("horizontal", 2))}";
        if (now != last) Engine.Print($"parity: {now}");
        last = now;
        for (int player = 1; player <= 2; ++player)
        {
            if (Input.ActionPressed("jump", player)) Engine.Print($"parity: {player} jumps, down {B(Input.ActionDown("jump", player))}");
            if (Input.ActionReleased("jump", player)) Engine.Print($"parity: {player} lands");
        }
        if (Input.LastDevice() != "") Engine.Print($"parity: on {Input.LastDevice()}");
        if (frames == 42)
        {
            Input.SetDevices(1, "keyboard_left");
            Input.SetDevices(2, "Keyboard_Right, pad1");
            Engine.Print($"parity: now '{Input.Devices(1)}', '{Input.Devices(2)}'");
        }
        if (Input.LastDevice() == "pad1")
        {
            Input.SetDevices(1, "pad2");
            Input.SetDevices(2, "");
            Engine.Print($"parity: joined '{Input.Devices(1)}', '{Input.Devices(2)}'");
        }
        if (frames == 100) Game.Quit();
    }
}
