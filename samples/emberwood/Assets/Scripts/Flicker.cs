using Ayana;
using System;
using System.Numerics;

/// <summary>Firelight: a translucent glow sprite whose size and strength waver. Deterministic (the clock and
/// the object's position), so playtests repeat exactly.</summary>
public class Flicker : Behaviour
{
    public float Amount = 0.08f;

    Vector3 scale;
    float phase, time;

    public override void OnStart()
    {
        scale = Entity.Scale;
        phase = Position.X * 1.7f + Position.Y * 2.3f;
    }

    public override void OnUpdate(float dt)
    {
        time += dt;
        float wave = MathF.Sin(time * 9.3f + phase) * 0.55f + MathF.Sin(time * 23.1f + phase * 2f) * 0.45f;
        float k = 1f + wave * Amount;
        Entity.Scale = new Vector3(scale.X * k, scale.Y * k, 1f);
        World.SetColor(Entity, new Vector4(1f, 1f, 1f, 0.88f + wave * 0.12f));
    }
}
