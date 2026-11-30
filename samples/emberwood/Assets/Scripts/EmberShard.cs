using Ayana;

/// <summary>An ember shard: walking into it collects it.</summary>
public class EmberShard : Behaviour
{
    bool taken;
    GameManager game = null!;

    public override void OnStart() => game = World.Game();

    public override void OnTriggerEnter(Entity other)
    {
        if (taken || other.IsNone || other.Tag != "Player") return;
        taken = true;
        game.CollectEmber();
        Audio.Play("Audio/pickup.wav", 0.9f);
        Engine.Print($"Ember shard {game.Embers} of {World.EmbersNeeded}");
        if (game.Embers >= World.EmbersNeeded) game.Show("Embers", 5f);
        if (Scene.Find("Shard Glow " + Name[^1]) is Entity glow) glow.Active = false;
        Entity.Destroy();
    }
}
