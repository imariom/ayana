// Written by Flow from CoinPickup.flow. Change the graph: what's changed here is lost. 90194907289ebf32
using Ayana;
using System;
using System.Numerics;

public class CoinPickup : Behaviour
{
    [Range(1, 10, 1)] public double Value = 1;  // How many coins it's worth
    double baseHeight = 0;

    public override void OnStart()
    {
        baseHeight = Entity.Position.Y;
    }

    public override void OnUpdate(float dt)
    {
        Entity.LocalPosition = new Vector3(Entity.Position.X, (float)(baseHeight + Math.Sin(double.DegreesToRadians(Game.Time() * 230)) * 0.08), Entity.Position.Z);
    }

    public override void OnTriggerEnter(Entity other)
    {
        // Only the player picks it up
        if (other.Tag == "Player")
        {
            Events.Emit("coin", Value);
            Audio.Play("Audio/coin.wav", 0.8f);
            Entity.Destroy();
        }
    }
}
