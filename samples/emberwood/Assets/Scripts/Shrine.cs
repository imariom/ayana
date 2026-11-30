using Ayana;

/// <summary>The shrine north of the village: bring it all the embers to win.</summary>
public class Shrine : Behaviour
{
    bool hinted;

    public override void OnUpdate(float dt)
    {
        PlayerController? player = World.Player;
        if (World.Won || player == null || World.Distance(player.Position, Position) > 2.6f)
        {
            hinted = false;
            return;
        }
        if (World.Embers < World.EmbersNeeded)
        {
            if (!hinted) GameManager.Instance?.Show("Shrine", 3f);
            hinted = true;
            return;
        }
        World.Won = true;
        World.SetFrame(Entity, 1);
        if (Scene.Find("Shrine Glow") is Entity glow) glow.Active = true;
        Audio.Play("Audio/shrine.wav", 1f);
        GameManager.Instance?.Show("Win", 600f);
        Engine.Print("The shrine burns again: Emberwood is safe!");
    }
}
