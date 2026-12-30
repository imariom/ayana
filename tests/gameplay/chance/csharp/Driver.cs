// Chance parity (tests/gameplay/chance): the same as Driver.lua and Driver.cpp.
using Ayana;
using System.Numerics;

public class Driver : Behaviour
{
    static string Yes(bool b) => b ? "true" : "false";

    static bool Fails(System.Action a)
    {
        try { a(); return false; }
        catch (ScriptException) { return true; }
    }

    public override void OnStart()
    {
        Engine.Print($"parity: numbers {Text.Number(3)} {Text.Number(2.5)} {Text.Number(-0.0001)} {Text.Number(1234567.891, 1)} {Text.Number(2.0 / 3.0)} {Text.Number(0.5, 0)}");
        Engine.Print($"parity: vector {Text.Vector(new Vector3(1, 2.5f, -0.25f))}");
        Engine.Print($"parity: too many decimals fail {Yes(Fails(() => Text.Number(1, 12)))}");
        for (int i = 1; i <= 5; i++)
            Engine.Print($"parity: {Text.Number(Game.Random())} {Text.Number(Game.Random(-5, 5))} {Text.Number(Game.RandomInt(1, 6))}");
        Entity door = Scene.Find("Door")!.Value;
        Engine.Print($"parity: called {Yes(door.Call("open_door"))} {Yes(door.Call("OpenDoor"))} {Yes(door.Call("openDoor"))}");
        Engine.Print($"parity: nothing by that name {Yes(door.Call("close"))}");
    }
}
