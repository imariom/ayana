using Ayana;
using System;
using System.Collections.Generic;

/// <summary>The game: how far the hero has got, the seeded random generator, and the banners (pre-drawn
/// sprites). R restarts after winning. Other scripts find it with World.Game().</summary>
public class GameManager : Behaviour
{
    // Set here rather than in OnStart: others may use them before this script has started.
    public Random Random { get; private set; } = new(36); // one generator: the same input plays the same game
    public int Embers { get; private set; }
    public bool Won { get; private set; }

    Dictionary<string, Entity> banners = new(); // filled in OnStart: not readonly, so a hot reload keeps it
    string current = "";
    float timeLeft;

    public override void OnStart()
    {
        foreach (string name in new[] { "Title", "Chest", "Shrine", "Win", "Fallen" })
            if (Scene.Find("Banner " + name) is Entity e) banners[name] = e;
        Show("Title", 7f);
        Engine.Print("Emberwood: find the 3 ember shards and light the shrine");
    }

    public void Show(string name, float seconds)
    {
        if (current.Length > 0 && banners.TryGetValue(current, out Entity old)) old.Active = false;
        current = name;
        timeLeft = seconds;
        if (banners.TryGetValue(name, out Entity next)) next.Active = true;
    }

    public void CollectEmber() => Embers++;

    public void Win() => Won = true;

    public Entity? Banner => current.Length > 0 && banners.TryGetValue(current, out Entity e) ? e : null;

    public override void OnUpdate(float dt)
    {
        if (Won && Input.Pressed("r")) Game.Restart();
        if (current.Length == 0 || (Won && current == "Win")) return;
        timeLeft -= dt;
        if (timeLeft <= 0f && banners.TryGetValue(current, out Entity e))
        {
            e.Active = false;
            current = "";
        }
    }
}
