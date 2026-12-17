using Ayana;
using System;
using System.Numerics;

/// <summary>The stream's surface rises and sinks a little.</summary>
public class StreamWater : Behaviour
{
    Vector3 home;

    public override void OnStart() => home = Position;

    public override void OnUpdate(float dt) => Position = home + new Vector3(0, MathF.Sin((float)Game.Time() * 0.9f) * 0.03f, 0);
}
