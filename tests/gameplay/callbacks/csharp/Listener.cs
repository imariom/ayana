// Timers and events parity (tests/gameplay/callbacks): the same as Listener.lua and Listener.cpp.
using Ayana;
using System;

public class Listener : Behaviour
{
    public static string Describe(Value v) => v.Type switch
    {
        Value.Kind.Nil => "nil",
        Value.Kind.Bool => v.AsBool ? "true" : "false",
        Value.Kind.Number => ((long)Math.Floor(v.AsNumber + 0.5)).ToString(),
        Value.Kind.Vector => $"({(long)Math.Floor(v.AsVector.X + 0.5)},{(long)Math.Floor(v.AsVector.Y + 0.5)},{(long)Math.Floor(v.AsVector.Z + 0.5)})",
        Value.Kind.Entity => $"entity {v.AsEntity!.Value.Name}",
        _ => v.AsString,
    };

    public override void OnStart()
    {
        Events.On("hit", v => Engine.Print($"parity: listener got {Describe(v)} at frame {Game.Frame()}"));
        Events.On("ping", () =>
        {
            Engine.Print("parity: listener got ping, sends pong");
            Events.Emit("pong", "from listener");
        });
    }
}
