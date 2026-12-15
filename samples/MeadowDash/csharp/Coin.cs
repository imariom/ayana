// Coin.cs: bobs with a tween; the hero picks it up for a point. The same as Coin.lua and Coin.cpp.
using Ayana;

public class Coin : Behaviour
{
    bool taken;

    public override void OnStart()
    {
        Tween.To(Entity, "position.y", Entity.Position.Y + 0.15f, 0.5, ease: "in_out", plays: 0, yoyo: true);
    }

    public override void OnTriggerEnter(Entity other)
    {
        if (taken || other.Tag != "Player") return;
        taken = true;
        Events.Emit("points", 1);
        Audio.Play("Audio/coin.wav", 0.8f);
        Tween.StopAll(Entity);
        Tween.To(Entity, "position.y", Entity.Position.Y + 1, 0.3, ease: "out");
        Tween.To(Entity, "SpriteRenderer.color.a", 0, 0.3, onDone: () => Entity.Destroy());
    }
}
