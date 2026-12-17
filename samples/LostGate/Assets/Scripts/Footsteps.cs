using Ayana;

/// <summary>The sound of the explorer's steps, when its clips say that a boot comes down.</summary>
public class Footsteps : Behaviour
{
    int steps;

    public override void OnAnimationEvent(string name)
    {
        if (name != "step" || Entity.AnimState() != "Move") return;
        steps++;
        float speed = Entity.AnimFloat("speed");
        if (speed > 0.6f) Audio.Play($"Audio/step{steps % 3 + 1}.wav", 0.18f + speed * 0.035f, 0.92f + steps * 37 % 10 * 0.016f);
    }
}
