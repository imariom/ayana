// Waiting parity (tests/gameplay/waiting): the same as Listener.lua and Listener.cpp.
using Ayana;

public class Listener : Behaviour
{
    public override void OnStart() => Tick();

    async void Tick()
    {
        while (true)
        {
            await Wait.Seconds(0.25);
            Engine.Print($"parity: listener tick at frame {Game.Frame()}");
        }
    }
}
