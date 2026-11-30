using Ayana;
using System;
using System.Collections.Generic;
using System.Numerics;

/// <summary>What the scripts share: the game's state, the seeded random generator and the live wolves.</summary>
public static class World
{
    public const float MapWidth = 48, MapHeight = 32;
    public const int EmbersNeeded = 3;

    public static Random Random = new(36); // one seeded generator: the same input plays the same game
    public static PlayerController? Player;
    public static readonly List<WolfAI> Wolves = new(16);
    public static int Embers;
    public static bool Won;

    public static void Reset()
    {
        Random = new Random(36);
        Player = null;
        Wolves.Clear();
        Embers = 0;
        Won = false;
    }

    /// <summary>The y-sort order of something whose feet are at `footY`: lower on screen draws later. The
    /// asset generator uses the same formula for the scenery.</summary>
    public static int Order(float footY) => 1000 - (int)MathF.Round(footY * 10f);

    public static float Distance(Vector3 a, Vector3 b) => Vector2.Distance(new Vector2(a.X, a.Y), new Vector2(b.X, b.Y));

    /// <summary>Moves one of the scene's burst emitters to `at` and emits `count` particles from it.</summary>
    public static void Burst(string emitter, Vector3 at, int count)
    {
        if (Scene.Find(emitter) is not Entity e) return;
        e.Position = at;
        e.Emit(count);
    }

    public static void SetFrame(Entity e, int frame)
    {
        if (e.SpriteRenderer is SpriteRenderer r) r.FirstFrame = frame;
    }

    public static void SetColor(Entity e, Vector4 color)
    {
        if (e.SpriteRenderer is SpriteRenderer r) r.Color = color;
    }

    public static void SetOrder(Entity e, int order)
    {
        if (e.SpriteRenderer is SpriteRenderer r) r.Order = order;
    }
}
