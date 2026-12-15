// Settings and localization parity (tests/gameplay/settings): the same as Driver.lua and Driver.cpp. English is the
// default language; Portuguese lacks some keys.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static string B(bool b) => b ? "true" : "false";
    static string R(Vector2 v) => $"{(long)v.X}x{(long)v.Y}";
    static string N(float x) => x == Math.Floor(x) ? ((long)x).ToString() : x.ToString();
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    public override void OnStart()
    {
        Engine.Print($"parity: fullscreen {B(Display.Fullscreen())}, resolution {R(Display.Resolution())}, vsync {B(Display.Vsync())}, cap {N(Display.FrameRateCap())}");
        Display.SetResolution(1280, 720);
        Display.SetVsync(false);
        Display.SetFrameRateCap(30);
        Display.SetFullscreen(true);
        Engine.Print($"parity: now fullscreen {B(Display.Fullscreen())}, resolution {R(Display.Resolution())}, vsync {B(Display.Vsync())}, cap {N(Display.FrameRateCap())}");
        Engine.Print($"parity: tiny window fails {B(Fails(() => Display.SetResolution(10, 10)))}, negative cap fails {B(Fails(() => Display.SetFrameRateCap(-1)))}");
        Engine.Print($"parity: language {Text.Language()}, {Text.LanguageCount()} languages: {Text.LanguageAt(1)} {Text.LanguageAt(2)}, language 3 fails {B(Fails(() => Text.LanguageAt(3)))}");
        Engine.Print($"parity: start '{Text.Get("menu.start")}', has quit {B(Text.Has("menu.quit"))}, missing '{Text.Get("menu.nope")}', has missing {B(Text.Has("menu.nope"))}");
        Text.SetLanguage("pt");
        Engine.Print($"parity: in {Text.Language()}: start '{Text.Get("menu.start")}', quit '{Text.Get("menu.quit")}', English only '{Text.Get("menu.only_en")}'");
        Engine.Print($"parity: French fails {B(Fails(() => Text.SetLanguage("fr")))}, still {Text.Language()}, two lines {System.Text.Encoding.UTF8.GetByteCount(Text.Get("help.lines"))}");
        Game.Quit();
    }
}
