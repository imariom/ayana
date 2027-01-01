// Morph targets parity (tests/gameplay/morphs): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    static string All(Entity e)
    {
        string all = "";
        for (int number = 1; e.MorphName(number) != ""; ++number)
        {
            string name = e.MorphName(number);
            all += $"{name}={R(e.Morph(name))} ";
        }
        return all;
    }

    Entity talker, still;
    int frames;

    public override void OnStart()
    {
        talker = Scene.Find("Talker")!.Value;
        still = Scene.Find("Still")!.Value;
        Engine.Print($"parity: still {All(still)}");
        still.ClearMorph("Nose");
        Engine.Print($"parity: as made {All(still)}");
        Engine.Print($"parity: no such one fails {B(Fails(() => still.SetMorph("Frown", 1)))}, to read {B(Fails(() => still.Morph("Frown")))}, without a model {B(Fails(() => Entity.SetMorph("Wide", 1)))}");
        Engine.Print($"parity: before the first '{still.MorphName(0)}', after the last '{still.MorphName(4)}', without a model '{Entity.MorphName(1)}'");
    }

    public override void OnUpdate(float dt)
    {
        ++frames;
        if (frames % 15 == 0) Engine.Print($"parity: talker {All(talker)}");
        if (frames == 20)
        {
            talker.SetMorph("Wide", 0.1f);
            talker.SetMorph("Wide", 0.2f);
            talker.SetMorph("Nose", 1.5f);
        }
        if (frames == 40) talker.ClearMorph("Wide");
        if (frames == 50) talker.ClearMorph();
        if (frames == 75) Game.Quit();
    }
}
