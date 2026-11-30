using Ayana;

/// <summary>The door at the end of the level: shows "CLEAR!" and restarts.</summary>
public class Goal : Behaviour
{
    bool cleared;
    float timer;

    public override void OnTriggerEnter(Entity other)
    {
        if (cleared || other.IsNone || other.Tag != "Player") return;
        cleared = true;
        timer = 3f;
        if (Scene.Find("Clear Banner") is Entity banner) banner.Active = true;
        Audio.Play("Audio/coin.wav", 1f, 1.5f);
        Engine.Print($"Level clear! Score: {Hud.Find().Score}");
    }

    public override void OnUpdate(float dt)
    {
        if (!cleared) return;
        timer -= dt;
        if (timer <= 0) Game.Restart();
    }
}
