using Ayana;
using System.Collections.Generic;

/// <summary>Starts the game and shows the banners (pre-drawn sprites). R restarts after winning.</summary>
public class GameManager : Behaviour
{
    public static GameManager? Instance;

    readonly Dictionary<string, Entity> banners = new();
    string current = "";
    float timeLeft;

    public override void OnStart()
    {
        World.Reset();
        Instance = this;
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

    public Entity? Banner => current.Length > 0 && banners.TryGetValue(current, out Entity e) ? e : null;

    public override void OnUpdate(float dt)
    {
        if (World.Won && Input.Pressed("r")) Game.Restart();
        if (current.Length == 0 || (World.Won && current == "Win")) return;
        timeLeft -= dt;
        if (timeLeft <= 0f && banners.TryGetValue(current, out Entity e))
        {
            e.Active = false;
            current = "";
        }
    }
}
