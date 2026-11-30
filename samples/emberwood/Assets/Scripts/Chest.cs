using Ayana;

/// <summary>The chest in the south-west clearing: it opens when the hero comes close and heals them.</summary>
public class Chest : Behaviour
{
    bool open;

    public override void OnUpdate(float dt)
    {
        PlayerController? player = World.Player;
        if (open || player == null || World.Distance(player.Position, Position) > 1.5f) return;
        open = true;
        World.SetFrame(Entity, 1);
        player.Heal();
        Audio.Play("Audio/chest.wav", 0.9f);
        GameManager.Instance?.Show("Chest", 3f);
    }
}
