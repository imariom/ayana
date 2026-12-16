// Debug drawing parity (tests/gameplay/draw): the same as Driver.lua and Driver.cpp. A shape drawn for one frame goes
// at the next; one drawn for seconds stays that long (real time).
using Ayana;
using System.Numerics;

public class Driver : Behaviour
{
    static string B(bool b) => b ? "true" : "false";

    public override void OnStart()
    {
        Engine.Print($"parity: enabled {B(Draw.Enabled())}, count {Draw.Count()}");
        Draw.Line(new Vector3(0, 0, 0), new Vector3(3, 1, 0));
        Draw.Box(new Vector3(1, 1, 0), new Vector2(2, 1), new Vector3(0, 1, 0), 0.5f, 30);
        Draw.Circle(new Vector3(-2, 0, 0), 1.5f, new Vector3(1, 0, 0));
        Draw.Text(new Vector3(0, 2, 0), "hello", new Vector3(1, 1, 0), 1.2f);
        Engine.Print($"parity: after four, count {Draw.Count()}");
        Draw.Cube(new Vector3(0, 0, 0), new Vector3(1, 2, 3), new Vector3(1, 0, 0), 0, new Vector3(0, 45, 0), true);
        Draw.Sphere(new Vector3(0, 1, 0), 2, null, 0.5f);
        Engine.Print($"parity: after the 3D ones, count {Draw.Count()}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 1 || f == 31 || f == 80) Engine.Print($"parity: frame {f} count {Draw.Count()}");
        if (f == 90)
        {
            Draw.Line(new Vector3(0, 0, 0), new Vector3(1, 0, 0));
            Draw.Line(new Vector3(0, 0, 0), new Vector3(0, 1, 0), null, 5);
            Engine.Print($"parity: frame 90 count {Draw.Count()}");
            Draw.Clear();
            Engine.Print($"parity: cleared, count {Draw.Count()}");
            Game.Quit();
        }
    }
}
