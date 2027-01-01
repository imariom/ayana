// A terrain with a cave, asked by scripts (tests/gameplay/caves): the same as Driver.lua and Driver.cpp.
using Ayana;
using System.Globalization;
using System.Numerics;

public class Driver : Behaviour
{
    Entity ground;
    int frames;

    static string F(float v) => v.ToString("0.0", CultureInfo.InvariantCulture);
    string Under(float x, float y, float z) => ground.TerrainPoint(new Vector3(x, y, z)) is Vector3 p ? F(p.Y) : "none";
    static string Meets(Vector3 from, Vector3 to) => Physics.Raycast3d(from, to) is RaycastHit hit ? F((hit.Point - from).Length()) : "nothing";

    public override void OnStart() => ground = Scene.Find("Ground")!.Value;

    public override void OnUpdate(float dt)
    {
        ++frames;
        if (frames == 5)
        {
            Engine.Print($"parity: on the hill {Under(0, 20, 0)}, in the cave {Under(0, 0, 0)}, beside it {Under(0, 0, 12)}, in the hole {Under(20.5f, 20, 20.5f)}");
            Engine.Print($"parity: on the hill {ground.TerrainLayer(new Vector3(0, 5, 0))}, in the cave {ground.TerrainLayer(new Vector3(0, -2, 0))}");
            Engine.Print($"parity: down on the hill {Meets(new Vector3(0, 20, 0), new Vector3(0, -20, 0))}, in the cave {Meets(Vector3.Zero, new Vector3(0, -20, 0))}, along it {Meets(Vector3.Zero, new Vector3(30, 0, 0))}, through the hole {Meets(new Vector3(20.5f, 20, 20.5f), new Vector3(20.5f, -20, 20.5f))}");
            Terrain3D terrain = ground.Terrain3D!.Value;
            terrain.CaveWalls = "Moss";
            Engine.Print($"parity: now {ground.TerrainLayer(new Vector3(0, -2, 0))}");
        }
        if (frames == 10) Game.Quit();
    }
}
