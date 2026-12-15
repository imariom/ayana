// Save data parity (tests/gameplay/save): the same as Driver.lua and Driver.cpp. Run 1 saves; Game.Restart()
// reloads the store from disk; run 2 reads it back.
using Ayana;
using System;

public class Driver : Behaviour
{
    static string Kind(Value v) => v.Type switch
    {
        Value.Kind.Bool => "bool",
        Value.Kind.Number => "number",
        Value.Kind.String => "string",
        Value.Kind.Vector => "vector",
        _ => "nil",
    };
    static long R(double x) => (long)Math.Floor(x + 0.5);
    static string Bool(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    int runs;

    public override void OnStart()
    {
        runs = (int)Save.Get("runs", 0).AsNumber + 1;
        Save.Set("runs", runs);
        Engine.Print($"parity: run {runs}");
        if (runs == 1)
        {
            Engine.Print($"parity: has name {Bool(Save.Has("name"))}, missing gives {Save.Get("missing", "fallback").AsString}, nil default {Bool(Save.Get("missing").IsNil)}");
            Save.Set("name", "Ayana");
            Save.Set("score", 12.5);
            Save.Set("alive", true);
            Save.Set("spawn", new System.Numerics.Vector3(1, 2, 3));
            Save.Set("temp", 1);
            Engine.Print($"parity: remove temp {Bool(Save.Remove("temp"))}, again {Bool(Save.Remove("temp"))}");
            Save.Set("gone", 5);
            Save.Set("gone", Value.Nil);
            Engine.Print($"parity: nil removes {Bool(!Save.Has("gone"))}");
            Engine.Print($"parity: empty key fails {Bool(Fails(() => Save.Set("", 1)))}, object fails {Bool(Fails(() => Save.Set("me", Entity)))}");
            Engine.Print($"parity: bad file name fails {Bool(Fails(() => Save.Write("../x", "")))}, read too {Bool(Fails(() => Save.Read("a/b")))}");
            Save.Write("slot1", "level=3;coins=40");
            Engine.Print($"parity: slot2 missing {Bool(Save.Read("slot2") == null)}");
            Save.Flush();
        }
        else
        {
            Value name = Save.Get("name"), score = Save.Get("score"), alive = Save.Get("alive"), spawn = Save.Get("spawn");
            Engine.Print($"parity: name {name.AsString} ({Kind(name)}), score x10 {R(score.AsNumber * 10)} ({Kind(score)}), alive {Bool(alive.AsBool)} ({Kind(alive)})");
            var p = spawn.AsVector;
            Engine.Print($"parity: spawn ({R(p.X)},{R(p.Y)},{R(p.Z)}) ({Kind(spawn)}), temp {Bool(Save.Has("temp"))}");
            Engine.Print($"parity: slot1 {Save.Read("slot1")}");
            Engine.Print($"parity: remove slot1 {Bool(Save.RemoveFile("slot1"))}, again {Bool(Save.RemoveFile("slot1"))}, read {Bool(Save.Read("slot1") == null)}");
        }
    }

    public override void OnUpdate(float dt)
    {
        if (Game.Frame() == 2)
        {
            if (runs == 1) Game.Restart();
            else Game.Quit();
        }
    }
}
