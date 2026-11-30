using Ayana;

/// <summary>An ember shard: walking into it collects it.</summary>
public class EmberShard : Behaviour
{
    bool taken;

    public override void OnTriggerEnter(Entity other)
    {
        if (taken || other.IsNone || other.Tag != "Player") return;
        taken = true;
        World.Embers++;
        Audio.Play("Audio/pickup.wav", 0.9f);
        Engine.Print($"Ember shard {World.Embers} of {World.EmbersNeeded}");
        if (World.Embers >= World.EmbersNeeded) GameManager.Instance?.Show("Shrine", 5f);
        if (Scene.Find("Shard Glow " + Name[^1]) is Entity glow) glow.Active = false;
        Entity.Destroy();
    }
}
