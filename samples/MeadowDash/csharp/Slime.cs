// Slime.cs: patrols two cells each way from where it starts, walking the level's tilemap (WalkTo). The same as
// Slime.lua and Slime.cpp.
using Ayana;
using System.Numerics;

public class Slime : Behaviour
{
    Entity map;
    Vector3 home;
    int dir = 1;

    public override void OnStart()
    {
        map = Scene.Find("Level")!.Value;
        home = Entity.Position;
    }

    public override void OnUpdate(float dt)
    {
        if (!Entity.Walking())
        {
            Entity.WalkTo(map, home + new Vector3(2 * dir, 0, 0), 1.5f, false);
            dir = -dir;
        }
        Entity.FlipX = Entity.Velocity.X < 0;
    }
}
