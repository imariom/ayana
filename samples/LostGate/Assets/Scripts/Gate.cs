using Ayana;
using System;
using System.Numerics;

/// <summary>The gate in the ruins: asleep until all the star shards are found, then a pane of light to walk through.</summary>
public class Gate : Behaviour
{
    public bool IsOpen { get; private set; }

    Entity pane, glow;
    Vector3 size;
    float since, bright, gone = -1f;

    public override void OnStart()
    {
        pane = Entity.FindChild("Portal")!.Value;
        glow = Entity.FindChild("Portal Light")!.Value;
        size = pane.Scale;
        bright = glow.Light!.Value.Intensity;
    }

    public void Open()
    {
        if (IsOpen) return;
        IsOpen = true;
        pane.Active = glow.Active = true;
        Entity.PlaySound();
        Camera.Shake(0.05f, 1.6f);
    }

    public override void OnTriggerEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Player") return;
        if (!IsOpen)
        {
            LostGate game = LostGate.Find();
            game.Say($"The gate sleeps. It wants five star shards; you have {game.Shards}.", 4f);
            return;
        }
        Vector3 beyond = Position + Entity.Forward * 3f;
        other.GetScript<Explorer>()!.WalkTo(new Vector3(beyond.X, other.Position.Y, beyond.Z));
        gone = 0f;
        LostGate.Find().Win();
    }

    public override void OnUpdate(float dt)
    {
        if (!IsOpen) return;
        since += dt;
        if (gone >= 0f && (gone += dt) > 0.75f && Scene.Find("Figure") is Entity figure) figure.Active = false; // through

        float grown = 1f - MathF.Exp(-since * 1.8f), now = (float)Game.Time();
        pane.Scale = new Vector3(size.X * grown * (1f + 0.015f * MathF.Sin(now * 3.1f)), size.Y * grown, size.Z);
        if (glow.Light is Light light) light.Intensity = bright * grown * (1f + 0.12f * MathF.Sin(now * 2.3f));
    }
}
