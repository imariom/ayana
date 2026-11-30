using Ayana;
using System;
using System.Collections.Generic;
using System.Numerics;

/// <summary>The map's measures, how the scripts find each other, and small helpers. There's no state here: it
/// lives in the scripts (the game's in GameManager), so it carries through a hot reload, which resets statics.
/// </summary>
public static class World
{
    public const float MapWidth = 48, MapHeight = 32;
    public const int EmbersNeeded = 3;

    // A script finds another once, in OnStart, and keeps it.
    public static GameManager Game() =>
        Scene.Find("Game")?.GetScript<GameManager>()
        ?? throw new InvalidOperationException("Emberwood needs the object 'Game' with a GameManager script");

    public static PlayerController Player() =>
        Scene.FindTag("Player")?.GetScript<PlayerController>()
        ?? throw new InvalidOperationException("Emberwood needs an object tagged 'Player' with a PlayerController");

    /// <summary>The wolves still standing, in Hierarchy order.</summary>
    public static List<WolfAI> Wolves()
    {
        var wolves = new List<WolfAI>();
        foreach (Entity e in Scene.FindAll("Enemy"))
            if (e.GetScript<WolfAI>() is { Alive: true } wolf) wolves.Add(wolf);
        return wolves;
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
