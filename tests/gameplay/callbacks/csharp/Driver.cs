// Timers and events parity (tests/gameplay/callbacks): the same as Driver.lua and Driver.cpp.
using Ayana;
using System.Numerics;

public class Driver : Behaviour
{
    int ticks;
    TimerHandle tick;
    EventSubscription hit;

    static string Bool(bool b) => b ? "true" : "false";

    public override void OnStart()
    {
        Timers.After(0.5, () => Engine.Print($"parity: after 0.5 at frame {Game.Frame()}"));
        Timers.After(0, () => Engine.Print($"parity: after 0 at frame {Game.Frame()}"));
        tick = Timers.Every(0.25, () =>
        {
            ticks++;
            Engine.Print($"parity: tick {ticks} at frame {Game.Frame()}");
            if (ticks == 3) Engine.Print($"parity: tick cancels itself {Bool(tick.Cancel())}");
        });
        TimerHandle never = Timers.After(1, () => Engine.Print("parity: a cancelled timer ran"));
        bool first = never.Cancel();
        Engine.Print($"parity: cancel {Bool(first)}, again {Bool(never.Cancel())}");
        hit = Events.On("hit", v => Engine.Print($"parity: driver got {Listener.Describe(v)}"));
        Events.On("pong", v => Engine.Print($"parity: driver got pong {Listener.Describe(v)}"));
    }

    public override void OnUpdate(float dt)
    {
        long f = Game.Frame();
        if (f == 10)
            Engine.Print($"parity: emit ran {Events.Emit("hit", 5)}");
        else if (f == 11)
        {
            Events.Emit("hit", "text");
            Events.Emit("hit", true);
            Events.Emit("hit", new Vector3(1, 2, 3));
            Events.Emit("hit", Entity);
            Events.Emit("hit");
        }
        else if (f == 12)
        {
            bool off = hit.Off();
            Engine.Print($"parity: off {Bool(off)}, again {Bool(hit.Off())}");
            Engine.Print($"parity: emit ran {Events.Emit("hit", 7)}");
            Engine.Print($"parity: nobody listens {Events.Emit("nothing")}");
        }
        else if (f == 13)
            Engine.Print($"parity: ping ran {Events.Emit("ping")}");
        else if (f == 14)
            Scene.Find("Listener")!.Value.Destroy();
        else if (f == 15)
            Engine.Print($"parity: after the listener went, emit ran {Events.Emit("hit", 1)}");
        else if (f == 50)
        {
            Game.Pause();
            Timers.After(0.25, () => Engine.Print($"parity: paused timer at frame {Game.Frame()}"));
        }
        else if (f == 80)
            Game.Resume(); // the 0.25 s timer fires 15 frames of game time later: frame 95
        else if (f == 100)
            Game.Quit();
    }
}
