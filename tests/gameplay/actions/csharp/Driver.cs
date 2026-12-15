// Input actions parity (tests/gameplay/actions): the same as Driver.lua and Driver.cpp. Run 1 reads the project's
// actions, then acts as a controls menu: it waits for a key and rebinds jump to it. Game.Restart() reloads the save
// data; run 2 finds the rebind and resets it.
using Ayana;
using System;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    int runs;
    string lastMove = "";
    bool rebound;

    public override void OnStart()
    {
        runs = (int)Save.Get("runs", 0).AsNumber + 1;
        Save.Set("runs", runs);
        Engine.Print($"parity: run {runs}");
        if (runs == 1)
        {
            Input.ResetBindings();
            Engine.Print($"parity: jump has {Input.BindingCount("jump")}: {Input.Binding("jump", 1)}, {Input.Binding("jump", 2)}, slot 3 '{Input.Binding("jump", 3)}'");
            Engine.Print($"parity: has move {B(Input.HasAction("move"))}, nope {B(Input.HasAction("nope"))}, steer 1 {Input.Binding("steer", 1)}, move 1 {Input.Binding("move", 1)}");
            Input.Rebind("jump", 3, "Mouse_Right");
            Engine.Print($"parity: added {Input.BindingCount("jump")}: {Input.Binding("jump", 3)}");
            Input.Rebind("jump", 3, "");
            Engine.Print($"parity: removed {Input.BindingCount("jump")}");
            Engine.Print($"parity: two keys fail {B(Fails(() => Input.Rebind("jump", 1, "a/d")))}, slot 0 fails {B(Fails(() => Input.Rebind("jump", 0, "k")))}, slot 4 fails {B(Fails(() => Input.Rebind("jump", 4, "k")))}");
            Engine.Print($"parity: unknown action fails {B(Fails(() => Input.Rebind("nope", 1, "k")))}, down too {B(Fails(() => Input.ActionDown("nope")))}");
            Engine.Print($"parity: vector of a button fails {B(Fails(() => Input.ActionVector("jump")))}, axis of a vector fails {B(Fails(() => Input.Axis("move")))}");
            Engine.Print($"parity: stick on an axis fails {B(Fails(() => Input.Rebind("steer", 1, "pad_left_stick")))}, reserved save key fails {B(Fails(() => Save.Set("@input.jump", "x")))}");
        }
        else
        {
            Engine.Print($"parity: jump after restart {Input.Binding("jump", 1)}, {Input.Binding("jump", 2)}");
            Input.ResetBindings("jump");
            Engine.Print($"parity: reset {Input.Binding("jump", 1)}");
        }
    }

    public override void OnUpdate(float dt)
    {
        if (runs == 2)
        {
            Game.Quit();
            return;
        }
        if (Input.ActionPressed("jump")) Engine.Print($"parity: jump pressed at {R(Game.Time()) / 10} tenths, down {B(Input.ActionDown("jump"))}");
        if (Input.ActionReleased("jump")) Engine.Print($"parity: jump released, down {B(Input.ActionDown("jump"))}");
        if (Input.ActionPressed("fire")) Engine.Print($"parity: fire pressed, axis {Input.ActionAxis("fire")}");
        var m = Input.ActionVector("move");
        var move = $"({R(m.X)},{R(m.Y)}) horizontal {R(Input.Axis("horizontal"))} vertical {R(Input.ActionAxis("vertical"))}";
        if (move != lastMove)
        {
            lastMove = move;
            Engine.Print($"parity: move x100 {move}");
        }
        if (!rebound && Game.Time() >= 1.0)
        {
            var key = Input.LastPressed();
            if (key != "")
            {
                rebound = true;
                Input.Rebind("jump", 1, key);
                Engine.Print($"parity: rebound jump to {Input.Binding("jump", 1)}, has {Input.BindingCount("jump")}, save hides it {B(Save.Get("@input.jump").Type == Value.Kind.Nil)}");
            }
        }
        if (Game.Time() >= 1.7) Game.Restart();
    }
}
