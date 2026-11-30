using Ayana;
using System;
using System.Numerics;

/// <summary>A trigger that disappears when the player touches it (+1 score), bobbing up and down.</summary>
public class CoinPickup : Behaviour
{
    float baseY;
    Hud hud = null!;

    public override void OnStart()
    {
        baseY = Position.Y;
        hud = Hud.Find();
    }

    public override void OnUpdate(float dt)
    {
        Vector3 p = Position;
        Position = new Vector3(p.X, baseY + (float)Math.Sin(Engine.Time() * 4 + p.X) * 0.08f, p.Z);
    }

    public override void OnTriggerEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Player") return;
        hud.Add(1);
        Audio.Play("Audio/coin.wav", 0.8f);
        Entity.Destroy();
    }
}
