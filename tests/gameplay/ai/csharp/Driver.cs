// AI parity (tests/gameplay/ai): the same as Driver.lua and Driver.cpp.
using System;
using System.Numerics;
using Ayana;

public class Driver : Behaviour
{
    static string S(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); }
        catch (Exception) { return true; }
        return false;
    }

    public override void OnStart()
    {
        Engine.Print($"parity: {S(Ai.Get(Entity, "alarm").AsBool)} {Ai.Get(Entity, "count").AsNumber} {Ai.Get(Entity, "word").AsString} {Ai.Get(Entity, "spot").AsVector.Y} {S(Ai.Get(Entity, "who").IsNil)}");
        Ai.Set(Entity, "word", "loud");
        Ai.Set(Entity, "spot", Entity.Position);
        Ai.Set(Entity, "who", Entity);
        Engine.Print($"parity: {Ai.Get(Entity, "word").AsString} {Ai.Get(Entity, "spot").AsVector.Y} {Ai.Get(Entity, "who").AsEntity!.Value.Name}");
        Ai.Set(Entity, "who", Value.Nil);
        Engine.Print($"parity: {S(!Fails(() => Ai.Get(Entity, "nothing")))}");
        Engine.Print($"parity: {S(!Fails(() => Ai.Step(Scene.Find("Thief")!.Value)))} {S(Ai.Finish(Entity))}");
        Events.On("looked", who => Engine.Print($"parity: {who.AsEntity!.Value.Name} looked, count {Ai.Get(Entity, "count").AsNumber}"));
        Events.On("noticed", who => Engine.Print($"parity: {who.AsEntity!.Value.Name} noticed {Senses.Target(who.AsEntity!.Value)!.Value.Name}"));
        Events.On("lost", who => Engine.Print($"parity: {who.AsEntity!.Value.Name} lost them"));
    }

    public void shout()
    {
        Engine.Print($"parity: shouts at {Ai.Get(Entity, "who").AsEntity!.Value.Name}, on {Ai.Step(Entity)}");
        Timers.After(0.5, () => Engine.Print($"parity: finished {S(Ai.Finish(Entity))}"));
    }

    public override void OnUpdate(float dt)
    {
        long f = Game.Frame();
        Entity thief = f < 130 ? Scene.Find("Thief") ?? Entity : Entity;
        if (f == 20)
        {
            Senses.Noise(new Vector3(3, 0, 0), 9, thief);
            Engine.Print($"parity: heard at {Senses.Place(Entity)!.Value.X}, {Senses.How(Entity)}, sees {S(Senses.Sees(Entity))}");
        }
        else if (f == 60) thief.Position = new Vector3(5, 0.7f, 0);
        else if (f == 120)
        {
            Engine.Print($"parity: alarm {S(Ai.Get(Entity, "alarm").AsBool)}, {Ai.Step(Entity)}, sure {Senses.Sure(Entity, thief)}");
            Ai.Stop(Entity);
        }
        else if (f == 125)
        {
            Engine.Print($"parity: stopped '{Ai.Step(Entity)}'");
            thief.Destroy();
        }
        else if (f == 130)
        {
            Ai.Restart(Entity);
            Engine.Print($"parity: again {S(Ai.Get(Entity, "alarm").AsBool)} {Ai.Get(Entity, "count").AsNumber}");
            Senses.Hurt(Entity, null, new Vector3(0, 0, 7));
            Engine.Print($"parity: {Senses.How(Entity)} from {Senses.Place(Entity)!.Value.Z}");
        }
        else if (f == 140)
        {
            Senses.Forget(Entity);
            Engine.Print($"parity: {S(Senses.Place(Entity) is null)} {S(Senses.Target(Entity) is null)}");
            Game.Quit();
        }
    }
}
