// Files and textures parity (tests/gameplay/files): the same as Manager.lua and Manager.cpp.
using Ayana;
using System;
using System.Numerics;

public class Manager : Behaviour
{
    static string Word(bool b) => b ? "true" : "false";

    static void Fails(string what, Action f)
    {
        bool failed = false;
        try { f(); }
        catch (Exception) { failed = true; }
        Engine.Print($"parity: {what} fails {Word(failed)}");
    }

    public override void OnStart()
    {
        string waves = Assets.ReadText("Data/waves.json");
        Engine.Print($"parity: {waves.Length} letters, first {waves[0]}");
        Engine.Print($"parity: {Assets.ReadText("Data/shop.csv").Substring(0, 10)}");
        Engine.Print($"parity: {Assets.ReadText("Localization/en.strings").Substring(0, 18)}");
        Engine.Print($"parity: exists {Word(Assets.Exists("Data/shop.csv"))} {Word(Assets.Exists("Data/none.csv"))}");
        Fails("a missing file", () => Assets.ReadText("Data/none.csv"));
        Fails("a scene", () => Assets.ReadText("Scenes/Main.scene"));

        string map = Texture.Create("map", 8, 4);
        Engine.Print($"parity: made {map}");
        Texture.Fill(map, -2, 1, 5, 99, new Vector3(1, 0, 0.2f));
        Texture.SetPixel("map", 7, 0, new Vector3(0, 1, 0));
        Texture.SetPixel(map, 8, 0, new Vector3(1, 1, 1));
        foreach (var (x, y) in new[] { (0, 0), (0, 1), (2, 3), (3, 3), (7, 0), (8, 0) })
        {
            Vector3 c = Texture.Pixel(map, x, y);
            Engine.Print($"parity: {x} {y} is {MathF.Round(c.X * 10)} {MathF.Round(c.Y * 10)} {MathF.Round(c.Z * 10)}");
        }
        Fails("too large a texture", () => Texture.Create("big", 5000, 4));
        Fails("a texture without a name", () => Texture.Create("", 4, 4));
        Fails("drawing into none", () => Texture.Fill("none", 0, 0, 1, 1, new Vector3(1, 1, 1)));
        Engine.Print($"parity: removed {Word(Texture.Remove(map))} {Word(Texture.Remove(map))}");
    }

    public override void OnUpdate(float dt)
    {
        if (Game.Frame() == 2) Game.Quit();
    }
}
