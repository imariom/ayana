using Ayana;
using System;
using System.Numerics;

/// <summary>A floating stone that carries the explorer: there, a short wait, and back. It's a Kinematic Rigidbody 3D, moved before
/// each physics step, so whoever stands on it rides along.</summary>
public class MovingStone : Behaviour
{
    /// <summary>Where it goes, from where it starts.</summary>
    public Vector3 To;
    public float Seconds = 4f; // one way
    public float Wait = 1.5f;  // at each end

    Vector3 home;
    float time;

    public override void OnStart() => home = Position;

    public override void OnFixedUpdate(float step)
    {
        time += step;
        float lap = time % (2f * (Seconds + Wait));
        float part = lap < Wait ? 0f : lap < Wait + Seconds ? (lap - Wait) / Seconds : lap < 2f * Wait + Seconds ? 1f : 1f - (lap - 2f * Wait - Seconds) / Seconds;
        part = part * part * (3f - 2f * part); // gently at both ends
        Position = home + To * part;
    }
}
