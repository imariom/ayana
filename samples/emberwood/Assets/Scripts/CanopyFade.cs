using Ayana;
using System;
using System.Numerics;

/// <summary>A tree whose crown can cover the hero: it turns see-through while the hero is behind it. The size
/// differs with the kind of tree.</summary>
public class CanopyFade : Behaviour
{
    public float HalfWidth = 1.1f;
    public float HalfHeight = 1.5f;

    float alpha = 1f;
    Vector3 center;
    PlayerController player = null!;

    public override void OnStart()
    {
        center = Position;
        player = World.Player();
    }

    public override void OnUpdate(float dt)
    {
        Vector3 p = player.Position;
        // "Behind" means the hero's feet are above the tree's foot and under its crown.
        bool behind = MathF.Abs(p.X - center.X) < HalfWidth && p.Y - 0.65f > center.Y - HalfHeight
            && p.Y < center.Y + HalfHeight;
        float target = behind ? 0.36f : 1f;
        if (MathF.Abs(alpha - target) < 0.001f) return;
        alpha += Math.Clamp(target - alpha, -4f * dt, 4f * dt);
        World.SetColor(Entity, new Vector4(1f, 1f, 1f, alpha));
    }
}
