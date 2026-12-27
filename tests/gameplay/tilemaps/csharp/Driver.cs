// Tilemaps parity (tests/gameplay/tilemaps): the same as Driver.lua and Driver.cpp. The map sits at x 10, scaled 2:
// cell (x, y) covers world x 10 + 2x to 12 + 2x.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity map, box;

    public override void OnStart()
    {
        map = Scene.Find("Map")!.Value;
        box = Scene.Find("Box")!.Value;
        Engine.Print($"parity: tile (0,0) {map.Tile(0, 0)}, (9,9) {map.Tile(9, 9)}, decor (2,3) {map.Tile(2, 3, "Decor")}, ground count {map.TileCount()}");
        Engine.Print($"parity: bad layer fails {B(Fails(() => map.Tile(0, 0, "Sky")))}, tile 32 fails {B(Fails(() => map.SetTile(0, 0, 32)))}, no tilemap fails {B(Fails(() => Entity.Tile(0, 0)))}");
        var cell = map.CellAt(new Vector3(15.5f, 1, 0));
        var center = map.CellCenter(2, 0);
        var corner = map.CellAt(new Vector3(9.9f, -0.1f, 0));
        Engine.Print($"parity: (15.5,1) is cell ({cell.X},{cell.Y}), cell (2,0) center x100 ({R(center.X)},{R(center.Y)}), (9.9,-0.1) is cell ({corner.X},{corner.Y})");
        map.SetTile(5, 0, 2);
        Engine.Print($"parity: set (5,0), count {map.TileCount()}, flood of 1s to 3 changed {map.FloodFill(0, 0, 3)}, (4,0) {map.Tile(4, 0)}, (5,0) {map.Tile(5, 0)}");
        Engine.Print($"parity: flood of empty decor space changed {map.FloodFill(2, 4, 6, "Decor")}, decor count {map.TileCount("Decor")}");
        map.ClearTiles("Decor");
        map.FillTiles(7, 0, 6, 0, 3);
        Engine.Print($"parity: decor cleared {map.TileCount("Decor")}, filled to (7,0) {map.Tile(7, 0)}, count {map.TileCount()}");
        // Terrains (D-222): tiles 0 to 8 of the 3 x 3 sheet are the corners, sides and middle of Grass.
        var land = Scene.Find("Land")!.Value;
        string Row(int y) => $"{land.Tile(0, y)} {land.Tile(1, y)} {land.Tile(2, y)} {land.Tile(3, y)}";
        land.FillTerrain(3, 0, 0, 2, "Grass");
        Engine.Print($"parity: grass rows {Row(2)} / {Row(1)} / {Row(0)}, terrain '{land.Terrain(1, 1)}', outside '{land.Terrain(9, 9)}'");
        land.SetTerrain(3, 2, "");
        land.SetTerrain(3, 1, "");
        land.SetTerrain(3, 0, "");
        Engine.Print($"parity: a column less {Row(2)} / {Row(1)} / {Row(0)}, count {land.TileCount()}");
        Engine.Print($"parity: no such terrain fails {B(Fails(() => land.SetTerrain(0, 0, "Lava")))}, no terrains fails {B(Fails(() => map.SetTerrain(0, 0, "Grass")))}");
        // A hexagonal grid (D-377), with a solid tile at (1, 1).
        var hive = Scene.Find("Hive")!.Value;
        var up = hive.CellNeighbor(0, 1, 2);
        var middle = hive.CellCenter((int)up.X, (int)up.Y);
        var back = hive.CellAt(middle);
        Engine.Print($"parity: hexagons: up right of (0,1) is ({up.X},{up.Y}), its middle x100 ({R(middle.X)},{R(middle.Y)}) is in ({back.X},{back.Y}), (0,0) to (3,-4) is {hive.CellDistance(0, 0, 3, -4)} steps");
        Engine.Print($"parity: side 7 fails {B(Fails(() => hive.CellNeighbor(0, 0, 7)))}, side 5 of a square fails {B(Fails(() => map.CellNeighbor(0, 0, 5)))}, a way of {Pathfinding.Find(hive, hive.CellCenter(0, 1), hive.CellCenter(2, 1)).Length} cells around a tile");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 60)
        {
            Engine.Print($"parity: frame 60 box on the tiles at y x100 {R(box.Position.Y)}");
            map.FillTiles(1, 0, 3, 0, -1);
            Engine.Print($"parity: erased under it, count {map.TileCount()}");
        }
        if (f == 120)
        {
            Engine.Print($"parity: frame 120 box fell through {B(box.Position.Y < 0)}");
            Game.Quit();
        }
    }
}
