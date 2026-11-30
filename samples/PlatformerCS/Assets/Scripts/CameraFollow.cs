using Ayana;
using System;
using System.Numerics;

/// <summary>Follows the player smoothly and stays inside the level. Attached to "Game Camera" (Camera, 2D).
/// In OnLateUpdate: after the player has moved this frame.</summary>
public class CameraFollow : Behaviour
{
    const float LevelLeft = -1, LevelRight = 64; // tile columns the camera may show
    const float LevelBottom = -4;                // lowest row worth showing
    Entity? target;

    public override void OnStart() => target = Scene.FindTag("Player");

    public override void OnLateUpdate(float dt)
    {
        if (target is not Entity t) return;
        Vector2 view = Game.ViewSize();
        Vector3 p = Position, tp = t.Position;
        float x = p.X + (tp.X - p.X) * Math.Min(1, dt * 6);
        float y = p.Y + (tp.Y + 1.5f - p.Y) * Math.Min(1, dt * 3);
        float halfW = view.X / 2, halfH = view.Y / 2;
        float minX = LevelLeft + halfW, maxX = LevelRight + 1 - halfW;
        x = minX <= maxX ? Math.Clamp(x, minX, maxX) : (LevelLeft + LevelRight + 1) / 2;
        y = Math.Max(y, LevelBottom + halfH);
        Position = new Vector3(x, y, p.Z);
    }
}
