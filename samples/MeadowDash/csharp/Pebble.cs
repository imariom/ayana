// Pebble.cs: thrown by the hero; knocks out the first slime it touches, and breaks on the ground. The same as
// Pebble.lua and Pebble.cpp.
using Ayana;

public class Pebble : Behaviour
{
    bool done;

    public override void OnStart() => Entity.Destroy(1.5f);

    public override void OnTriggerEnter(Entity other)
    {
        if (done) return;
        if (other.Tag == "Enemy")
        {
            done = true;
            Engine.Print($"game: a pebble knocked out {other.Name} at frame {Game.Frame()}");
            Audio.Play("Audio/hit.wav", 0.6f, 1.4f);
            Events.Emit("points", 5);
            other.Destroy();
            Entity.Destroy();
        }
        else if (other.Tag == "Ground")
        {
            done = true;
            Entity.Destroy();
        }
    }
}
