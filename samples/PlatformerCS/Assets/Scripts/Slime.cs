using Ayana;
using System.Numerics;

/// <summary>Walks back and forth around where it starts. Tag "Enemy": the player stomps it from above and gets
/// hurt from the side.</summary>
public class Slime : Behaviour
{
    public float Speed = 1.5f; // per slime in the Inspector

    const float Range = 2f;
    float originX;
    int dir = -1;

    public override void OnStart() => originX = Position.X;

    public override void OnUpdate(float dt)
    {
        float x = Position.X;
        if (x < originX - Range) dir = 1;
        else if (x > originX + Range) dir = -1;
        Entity.Velocity = new Vector3(dir * Speed, Entity.Velocity.Y, 0);
        Entity.FlipX = dir < 0;
    }
}
