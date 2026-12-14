// Game time parity (tests/gameplay/time): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;

public class Driver : Behaviour
{
    int frames;
    int steps; // physics steps (OnFixedUpdate)
    int stepsAtPause;

    static long Ms(double seconds) => (long)Math.Floor(seconds * 1000 + 0.5);
    static string Bool(bool b) => b ? "true" : "false";

    public override void OnStart()
    {
        Engine.Print($"parity: start frame {Game.Frame()} scale {Ms(Game.TimeScale())} paused {Bool(Game.Paused())}");
    }

    public override void OnFixedUpdate(float step) => steps++;

    public override void OnUpdate(float dt)
    {
        frames++;
        if (Game.Frame() != frames) Engine.Print($"parity: frame {Game.Frame()} in update {frames}");
        if (dt != Game.Delta()) Engine.Print($"parity: dt {dt} isn't game.delta() {Game.Delta()}");
        if (frames == 10)
        {
            Engine.Print($"parity: frame 10 dt {Ms(dt)} unscaled {Ms(Game.UnscaledDelta())} steps {steps}");
            Game.SetTimeScale(0.5f);
        }
        else if (frames == 11)
            Engine.Print($"parity: slow dt {Ms(dt)} unscaled {Ms(Game.UnscaledDelta())} scale {Ms(Game.TimeScale())}");
        else if (frames == 20)
        {
            Game.Pause();
            Engine.Print($"parity: pausing, paused {Bool(Game.Paused())}, steps {steps}");
        }
        else if (frames == 21)
        {
            stepsAtPause = steps; // frame 20 stepped before the pause applied
            Engine.Print($"parity: paused {Bool(Game.Paused())} dt {Ms(dt)} unscaled {Ms(Game.UnscaledDelta())} scale {Ms(Game.TimeScale())}");
        }
        else if (frames == 25)
        {
            Engine.Print($"parity: steps while paused {steps - stepsAtPause}, game time {Ms(Game.Time())}");
            Game.Resume();
        }
        else if (frames == 26)
            Engine.Print($"parity: resumed {Bool(!Game.Paused())} dt {Ms(dt)}");
        else if (frames == 30)
            Game.SetTimeScale(1);
        else if (frames == 40)
        {
            Engine.Print($"parity: quitting at game time {Ms(Game.Time())}, steps {steps}");
            Game.Quit();
        }
        else if (frames > 40)
            Engine.Print("parity: still running after game.quit()");
    }
}
