// Gameplay scripts in C# (M3 step 8, D-057): a class deriving from Behaviour, attached to an object with a
// C# Script component (Inspector > Add Component). Like a Lua script, it gets callbacks and reaches the engine
// through its Entity (the generated API, Ayana.Engine.g.cs).
//
//     public class Spinner : Behaviour
//     {
//         public float Speed = 90;          // shown in the Inspector; each object can override it
//         public override void OnUpdate(float dt) => Entity.Rotation += Speed * dt;
//     }

using System;
using System.Numerics;

namespace Ayana;

/// <summary>The base class of C# gameplay scripts. Public fields of type float, double, int, bool, string,
/// Vector2 and Vector3 (and private ones marked [Expose]) are script properties: the Inspector shows them and
/// each object can override their defaults.</summary>
public abstract class Behaviour
{
    Entity _entity;

    /// <summary>The object this script is attached to. (A reference, so `Entity.Name = "x"` works on the
    /// struct.)</summary>
    public ref readonly Entity Entity => ref _entity;

    internal void Attach(Entity entity) => _entity = entity;

    /// <summary>Once, when Play starts (or when the object is spawned).</summary>
    public virtual void OnStart() { }

    /// <summary>Every frame, before physics; dt in seconds.</summary>
    public virtual void OnUpdate(float dt) { }

    /// <summary>A trigger collider started overlapping (on either side).</summary>
    public virtual void OnTriggerEnter(Entity other) { }

    /// <summary>A trigger collider stopped overlapping.</summary>
    public virtual void OnTriggerExit(Entity other) { }

    /// <summary>Two solid colliders started touching.</summary>
    public virtual void OnCollisionEnter(Entity other) { }

    /// <summary>Two solid colliders stopped touching.</summary>
    public virtual void OnCollisionExit(Entity other) { }

    /// <summary>The object's name (a shortcut for Entity.Name).</summary>
    public string Name { get => Entity.Name; set => Entity.Name = value; }

    /// <summary>The object's position in world space (a shortcut for Entity.Position).</summary>
    public Vector3 Position { get => Entity.Position; set => Entity.Position = value; }
}

/// <summary>Makes a private field a script property (public fields are already).</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class ExposeAttribute : Attribute { }

/// <summary>Keeps a public field out of the Inspector.</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class HideAttribute : Attribute { }
