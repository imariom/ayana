using Ayana;

/// <summary>The chest in the south-west clearing: it opens when the hero comes close and heals them.</summary>
public class Chest : Behaviour
{
    bool open;
    GameManager game = null!;
    PlayerController player = null!;

    public override void OnStart()
    {
        game = World.Game();
        player = World.Player();
    }

    public override void OnUpdate(float dt)
    {
        if (open || World.Distance(player.Position, Position) > 1.5f) return;
        open = true;
        World.SetFrame(Entity, 1);
        player.Heal();
        Audio.Play("Audio/chest.wav", 0.9f);
        game.Show("Chest", 3f);
    }
}
