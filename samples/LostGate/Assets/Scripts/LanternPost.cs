using Ayana;
using System;

/// <summary>A lantern post: fills the explorer's lantern, and is where it wakes up when the light goes out.</summary>
public class LanternPost : Behaviour
{
    Entity glow;
    float bright;

    public override void OnStart()
    {
        glow = Entity.FindChild("Post Light")!.Value;
        bright = glow.Light!.Value.Intensity;
    }

    public override void OnTriggerEnter(Entity other)
    {
        if (!other.IsNone && other.Tag == "Player") LostGate.Find().Refill(other.Position);
    }

    public override void OnUpdate(float dt)
    {
        float now = (float)Game.Time() + Position.X;
        if (glow.Light is Light light) light.Intensity = bright * (1f + 0.06f * MathF.Sin(now * 9f) + 0.05f * MathF.Sin(now * 14.7f));
    }
}
