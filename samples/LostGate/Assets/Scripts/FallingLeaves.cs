using Ayana;
using System;
using System.Collections.Generic;
using System.Numerics;

/// <summary>Leaves that drift down around the camera. There's only a small cloud of them: one that leaves it on one side comes back
/// on the other, so it never ends.</summary>
public class FallingLeaves : Behaviour
{
    public Vector3 Room = new(22, 9, 22);

    readonly List<(Entity Leaf, Vector3 Start, float Fall, float Turn, float Phase)> leaves = new();

    public override void OnStart()
    {
        var random = new Random(5);
        float Any(float from, float to) => from + (float)random.NextDouble() * (to - from);
        for (int i = 1; Entity.FindChild($"Leaf {i}") is Entity leaf; ++i)
            leaves.Add((leaf, new Vector3(Any(0, Room.X), Any(0, Room.Y), Any(0, Room.Z)), Any(0.45f, 1.0f), Any(40, 160), Any(0, 6.28f)));
    }

    public override void OnLateUpdate(float dt)
    {
        if (Ayana.Camera.Main() is not Entity camera) return;
        Vector3 corner = camera.Position + camera.Forward * (Room.Z * 0.4f) - Room / 2;
        float now = (float)Game.Time();
        static float Wrap(float v, float size) => v - MathF.Floor(v / size) * size;
        foreach (var (leaf, start, fall, turn, phase) in leaves)
        {
            float sway = now * 1.1f + phase;
            var at = start + new Vector3(now * 0.5f + MathF.Sin(sway) * 0.6f, -now * fall, now * 0.22f + MathF.Cos(sway * 0.8f) * 0.5f);
            leaf.Position = corner + new Vector3(Wrap(at.X - corner.X, Room.X), Wrap(at.Y - corner.Y, Room.Y), Wrap(at.Z - corner.Z, Room.Z));
            leaf.Rotation3d = new Vector3(MathF.Sin(sway) * 55f, now * turn, MathF.Cos(sway * 1.3f) * 45f);
        }
    }
}
