// Waiting parity (tests/gameplay/waiting): the same as Driver.lua and Driver.cpp.
using Ayana;

public class Driver : Behaviour
{
    public override void OnStart()
    {
        Sequence();
        Engine.Print("parity: on_start goes on");
        AlreadyTrue();
    }

    async void Sequence()
    {
        Engine.Print($"parity: run starts at frame {Game.Frame()}");
        await Wait.Seconds(0.5);
        Engine.Print($"parity: waited 0.5 s, frame {Game.Frame()}");
        await Wait.Frames(3);
        Engine.Print($"parity: waited 3 frames, frame {Game.Frame()}");
        await Wait.Until(() => Game.Frame() >= 40);
        Engine.Print($"parity: waited until frame 40, frame {Game.Frame()}");
        await Wait.Seconds(0);
        Engine.Print($"parity: waited a frame, frame {Game.Frame()}");
        Game.Pause();
        await Wait.Seconds(0.25);
        Engine.Print($"parity: waited 0.25 s across a pause, frame {Game.Frame()}");
        await Wait.Frames(5);
        Game.Quit();
    }

    async void AlreadyTrue()
    {
        await Wait.Until(() => true);
        Engine.Print($"parity: an already true condition doesn't wait, frame {Game.Frame()}");
    }

    public override void OnUpdate(float dt)
    {
        long f = Game.Frame();
        if (f == 20) Scene.Find("Listener")!.Value.Destroy();
        else if (f == 56) Game.Resume();
    }
}
