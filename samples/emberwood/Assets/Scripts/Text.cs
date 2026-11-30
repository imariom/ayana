using Ayana;
using System.Numerics;

/// <summary>Text: attach it to an object with a C# Script component. See docs/SCRIPTING.md for the API.</summary>
public class Text : Behaviour
{
    public float Speed = 1;               // shown in the Inspector; each object can override it

    public override void OnStart()
    {
        Engine.Print($"{Name} started");
    }

    public override void OnUpdate(float dt)
    {
    }
}
