using Ayana;
using System;
using System.Numerics;

/// <summary>A tree whose crown can cover the hero: it turns see-through while the hero is behind it.</summary>
public class CanopyFade : Behaviour
{
    float alpha = 1f;
    Vector3 center;

    public override void OnStart() => center = Position;

    public override void OnUpdate(float dt)
    {
        PlayerController? player = World.Player;
        if (player == null) return;
        Vector3 p = player.Position;
        // The tree is 2 x 3 units around its center; "behind" means above its foot and under its crown.
        bool behind = MathF.Abs(p.X - center.X) < 1.1f && p.Y - 0.65f > center.Y - 1.5f && p.Y < center.Y + 1.6f;
        float target = behind ? 0.38f : 1f;
        if (MathF.Abs(alpha - target) < 0.001f) return;
        alpha += Math.Clamp(target - alpha, -4f * dt, 4f * dt);
        World.SetColor(Entity, new Vector4(1f, 1f, 1f, alpha));
    }
}
