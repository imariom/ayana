using Ayana;
using System;
using System.Numerics;

/// <summary>Follows the hero smoothly and stays inside the map. In OnLateUpdate: after the hero has moved this
/// frame. (The HUD is game UI now, D-112: it stays on screen by itself.)</summary>
public class CameraFollow : Behaviour
{
    public float Smoothing = 8f;

    PlayerController player = null!;

    public override void OnStart() => player = World.Player();

    public override void OnLateUpdate(float dt)
    {
        Vector2 view = Game.ViewSize();
        float halfW = view.X / 2f, halfH = view.Y / 2f;
        Vector3 target = player.Position;
        Vector3 p = Position;
        float k = MathF.Min(1f, dt * Smoothing);
        p.X += (target.X - p.X) * k;
        p.Y += (target.Y - p.Y) * k;
        p.X = halfW * 2f >= World.MapWidth ? World.MapWidth / 2f : Math.Clamp(p.X, halfW, World.MapWidth - halfW);
        p.Y = halfH * 2f >= World.MapHeight ? World.MapHeight / 2f : Math.Clamp(p.Y, halfH, World.MapHeight - halfH);
        Position = p;
    }
}
