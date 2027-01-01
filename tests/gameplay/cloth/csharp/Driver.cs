// Cloth cut by a script (tests/gameplay/cloth): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    Entity curtain;
    int frames;

    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    string Cut(float height) => B(curtain.CutCloth(new Vector3(-1, height, 0), new Vector3(1, height, 0)));

    public override void OnStart()
    {
        curtain = Scene.Find("Curtain")!.Value;
        Engine.Print($"parity: before it's made {Cut(3.45f)}, without one fails {B(Fails(() => Entity.CutCloth(new Vector3(0, 0, 0), new Vector3(1, 0, 0))))}");
        Cloth cloth = curtain.Cloth!.Value;
        cloth.TearsAt = 2.5f;
        Engine.Print($"parity: tears at {cloth.TearsAt}");
    }

    public override void OnUpdate(float dt)
    {
        ++frames;
        if (frames == 30)
        {
            Engine.Print($"parity: above it {Cut(6)}");
            Engine.Print($"parity: across it {Cut(3.45f)}");
            Engine.Print($"parity: there again {Cut(3.45f)}");
        }
        if (frames == 40) Engine.Print($"parity: higher up {Cut(3.7f)}");
        Cloth cloth = curtain.Cloth!.Value;
        if (frames == 45) cloth.Enabled = false;
        if (frames == 50) Engine.Print($"parity: switched off {Cut(3.45f)}");
        if (frames == 55) cloth.Enabled = true;
        if (frames == 80) Engine.Print($"parity: mended {Cut(3.45f)}");
        if (frames == 90) Game.Quit();
    }
}
