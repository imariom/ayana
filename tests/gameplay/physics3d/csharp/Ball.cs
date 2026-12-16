// The same as Ball.lua and Ball.cpp.
using Ayana;

public class Ball : Behaviour
{
    public override void OnTriggerEnter(Entity other) => Engine.Print($"parity: ball enters {other.Name}");
    public override void OnTriggerExit(Entity other) => Engine.Print($"parity: ball leaves {other.Name}");
    public override void OnCollisionEnter(Entity other) => Engine.Print($"parity: ball hits {other.Name}");
    public override void OnCollisionExit(Entity other) => Engine.Print($"parity: ball parts from {other.Name}");
}
