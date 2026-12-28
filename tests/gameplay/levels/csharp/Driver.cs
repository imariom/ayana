// Levels parity (tests/gameplay/levels): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 10000 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static string P(Vector2? c) => c is Vector2 v ? $"({v.X},{v.Y})" : "none";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    public override void OnStart()
    {
        var map = Scene.Find("Map")!.Value;
        var land = Scene.Find("Land")!.Value;
        Levels.Start("dungeon", 48, 24, 2026);
        int n = Levels.Rooms("dungeon", 6, 4, 8);
        var room = Levels.Room("dungeon", 1)!.Value;
        int doors = Levels.Replace("dungeon", "#,#/?.?", "#+#/???");
        Engine.Print($"parity: {n} rooms, the first at ({room.X},{room.Y}) of {room.Width} x {room.Height}, room 99 is there {B(Levels.Room("dungeon", 99) != null)}, {doors} doors");
        Engine.Print($"parity: {Levels.Text("dungeon")}");
        Engine.Print($"parity: chance {R(Levels.Random("dungeon"))} {Levels.RandomInt("dungeon", 1, 6)} {Levels.RandomInt("dungeon", 1, 6)}, a floor {P(Levels.Pick("dungeon"))}, the way out {P(Levels.Farthest("dungeon", room.X, room.Y))}, no x {P(Levels.Pick("dungeon", "x"))}");
        Levels.Start("cave", 40, 20, -5);
        Levels.Caves("cave", 0.52f);
        Engine.Print($"parity: joined {Levels.Connect("cave", ",", 6)}");
        Levels.Noise("cave", "~", 0.55f, 6, ".");
        Engine.Print($"parity: {Levels.Text("cave")}");
        Engine.Print($"parity: noise x10000 {R(Levels.NoiseAt(3.25f, -7.5f))} {R(Levels.NoiseAt(3.25f, -7.5f, 9, 4, 1))}");
        Levels.Start("small", 6, 4, 1, ".");
        Levels.Write("small", 1, 1, "ab?/cd");
        Levels.Set("small", 5, 3, "z");
        Engine.Print($"parity: '{Levels.Get("small", 1, 2)}' '{Levels.Get("small", 3, 2)}' '{Levels.Get("small", 5, 3)}' outside '{Levels.Get("small", 6, 0)}', dots {Levels.Count("small", ".")}");
        Engine.Print($"parity: once unturned {Levels.Replace("small", ".z", "yx", 1, 1, false)} '{Levels.Get("small", 4, 3)}{Levels.Get("small", 5, 3)}'");
        Engine.Print($"parity: laid {map.LayTiles("dungeon", "#", 5)} walls, {map.LayTiles("dungeon", "+", 7, 10, 0, "Decor")} doors, wall {map.Tile(0, 0)}, floor {map.Tile(room.X, room.Y)}, decor {map.TileCount("Decor")}");
        Engine.Print($"parity: laid {land.LayTerrain("small", ".", "Grass", 1, 1)} grass, '{land.Terrain(1, 1)}' {land.Tile(1, 1)}, beside it '{land.Terrain(2, 2)}'");
        Engine.Print($"parity: no plan fails {B(Fails(() => Levels.Rooms("none", 3)))}, two marks fail {B(Fails(() => Levels.Set("small", 0, 0, "ab")))}, sizes that differ fail {B(Fails(() => Levels.Replace("small", "..", ".")))}, too large fails {B(Fails(() => Levels.Start("big", 5000, 5000, 1)))}, no tile 99 {B(Fails(() => map.LayTiles("small", ".", 99)))}");
        Game.Quit();
    }
}
