using Ayana;
using System;
using System.Numerics;

/// <summary>A star shard: turns and floats until the explorer touches it.</summary>
public class StarShard : Behaviour
{
    Vector3 home;
    float taken = -1f;

    public override void OnStart() => home = Position;

    public override void OnTriggerEnter(Entity other)
    {
        if (taken >= 0f || other.IsNone || other.Tag != "Player") return;
        taken = 0f;
        Audio.Play("Audio/star.wav", 0.8f);
        LostGate.Find().TakeShard();
    }

    public override void OnUpdate(float dt)
    {
        float now = (float)Game.Time() + home.X;
        Entity.Rotation3d = new Vector3(0, now * (taken < 0f ? 70f : 70f) + (taken > 0f ? taken * 900f : 0f), 0);
        if (taken < 0f)
        {
            Position = home + new Vector3(0, MathF.Sin(now * 1.8f) * 0.09f, 0);
            return;
        }
        taken += dt; // up and away
        Position = home + new Vector3(0, taken * 2.2f, 0);
        Entity.Scale = Vector3.One * MathF.Max(0.01f, 1f - taken / 0.55f);
        if (taken > 0.55f) Entity.Destroy();
    }
}
