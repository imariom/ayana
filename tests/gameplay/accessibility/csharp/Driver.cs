// Accessibility parity (tests/gameplay/accessibility): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;
using System.Collections;

public class Driver : Behaviour
{
    static string B(bool b) => b ? "true" : "false";
    static string N(float x) => x == Math.Floor(x) ? ((long)x).ToString() : x.ToString();
    static string Lines() => Captions.Current().Replace("\n", " / ");
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    static void Settings() => Engine.Print($"parity: text {N(Accessibility.TextScale())}, ui {N(Accessibility.UiScale())}, filter {Accessibility.ColorFilter()}, still {B(Accessibility.ReduceMotion())}, captions {B(Captions.Enabled())}");

    public override async void OnStart()
    {
        Entity door = Scene.Find("Door")!.Value;
        Settings();
        Accessibility.SetTextScale(1.5f);
        Accessibility.SetUiScale(2);
        Accessibility.SetColorFilter("deuteranopia");
        Accessibility.SetReduceMotion(true);
        Captions.SetEnabled(true);
        Captions.SetBackground(0.5f);
        Settings();
        Engine.Print($"parity: huge text fails {B(Fails(() => Accessibility.SetTextScale(4)))}, tiny ui fails {B(Fails(() => Accessibility.SetUiScale(0.1f)))}, unknown filter fails {B(Fails(() => Accessibility.SetColorFilter("red")))}, filter {Accessibility.ColorFilter()}");
        Accessibility.SetColorFilter("tritanopia", 0.5f);
        Engine.Print($"parity: filter {Accessibility.ColorFilter()}");
        door.PlaySound();
        Scene.Find("Far")!.Value.PlaySound();
        Captions.Show("Who is there?", 0.5f, "name.mia");
        Engine.Print($"parity: captions {Lines()}");
        Text.SetLanguage("pt");
        door.StopSound();
        Engine.Print($"parity: stopped {Lines()}");
        door.PlaySound();
        Engine.Print($"parity: again {Lines()}");
        await Wait.Seconds(1);
        Engine.Print($"parity: after a second {Lines()}");
        Captions.Clear();
        Engine.Print($"parity: cleared '{Lines()}'");
        Game.Quit();
    }
}
