// Analytics parity (tests/gameplay/analytics): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;

public class Driver : Behaviour
{
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    static void State() => Engine.Print($"parity: ask {B(Analytics.ShouldAsk())}, {Analytics.Consent()}");

    public override void OnStart()
    {
        State();
        Analytics.Event("before");
        Analytics.SetConsent(true);
        State();
        Analytics.Event("level_done", "Cave", 42.5f);
        Analytics.Event("died");
        Engine.Print($"parity: no name fails {B(Fails(() => Analytics.Event("")))}, a number that isn't one fails {B(Fails(() => Analytics.Event("x", "", float.NaN)))}");
        Analytics.SetConsent(false);
        State();
        Game.Quit();
    }
}
