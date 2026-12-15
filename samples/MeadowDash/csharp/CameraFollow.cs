// CameraFollow.cs: follows the hero smoothly, and keeps between the level's left edge and the door. The same as
// CameraFollow.lua and CameraFollow.cpp.
using Ayana;
using System;
using System.Numerics;

public class CameraFollow : Behaviour
{
    Entity? target;
    float rightEdge = 1000;

    public override void OnStart()
    {
        target = Scene.FindTag("Player");
        if (Scene.Find("Door") is Entity door) rightEdge = door.Position.X + 3;
        if (target is Entity t) Entity.Position = new Vector3(t.Position.X, t.Position.Y + 1.5f, Entity.Position.Z);
    }

    public override void OnLateUpdate(float dt)
    {
        if (target is not Entity t || !t.Exists) return;
        Vector2 half = Game.ViewSize() / 2;
        Vector3 p = Entity.Position, at = t.Position;
        float x = p.X + (at.X - p.X) * MathF.Min(1, dt * 6);
        float y = p.Y + (at.Y + 1.5f - p.Y) * MathF.Min(1, dt * 3);
        x = Math.Clamp(x, half.X, MathF.Max(half.X, rightEdge - half.X));
        y = MathF.Max(y, -4 + half.Y);
        Entity.Position = new Vector3(x, y, p.Z);
    }
}
