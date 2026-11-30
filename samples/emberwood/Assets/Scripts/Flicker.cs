using Ayana;
using System;

/// <summary>Firelight: a Light 2D whose strength and reach waver. Deterministic (the clock and the object's
/// position), so playtests repeat exactly.</summary>
public class Flicker : Behaviour
{
    public float Amount = 0.09f;

    float intensity, radius, phase, time;

    public override void OnStart()
    {
        if (Entity.Light2D is Light2D light)
        {
            intensity = light.Intensity;
            radius = light.Radius;
        }
        phase = Position.X * 1.7f + Position.Y * 2.3f;
    }

    public override void OnUpdate(float dt)
    {
        time += dt;
        float wave = MathF.Sin(time * 9.3f + phase) * 0.55f + MathF.Sin(time * 23.1f + phase * 2f) * 0.45f;
        if (Entity.Light2D is Light2D light)
        {
            light.Intensity = intensity * (1f + wave * Amount);
            light.Radius = radius * (1f + wave * Amount * 0.45f);
        }
    }
}
