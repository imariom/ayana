using Ayana;
using System.Numerics;

/// <summary>The shrine north of the village: bring it all the embers to win.</summary>
public class Shrine : Behaviour
{
    bool hinted;
    GameManager game = null!;
    PlayerController player = null!;

    public override void OnStart()
    {
        game = World.Game();
        player = World.Player();
    }

    public override void OnUpdate(float dt)
    {
        if (game.Won || World.Distance(player.Position, Position) > 2.6f)
        {
            hinted = false;
            return;
        }
        if (game.Embers < World.EmbersNeeded)
        {
            if (!hinted) game.Show("Shrine", 3f);
            hinted = true;
            return;
        }
        game.Win();
        World.SetFrame(Entity, 1);
        if (Entity.SpriteRenderer is SpriteRenderer stone) stone.Emissive = 0.6f; // the lit stone shines
        World.Burst("Wolf Burst", Position + new Vector3(0, 0.6f, 0), 96);
        if (Scene.Find("Shrine Glow") is Entity glow) glow.Active = true;
        Audio.Play("Audio/shrine.wav", 1f);
        game.Show("Win", 600f);
        Engine.Print("The shrine burns again: Emberwood is safe!");
    }
}
