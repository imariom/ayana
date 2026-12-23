// Gameplay scripts in C# (M3 step 8, D-057): a class deriving from Behaviour, added to an object as one of its
// scripts (Inspector > Add Component > C# Script). Like a Lua script, it gets callbacks and reaches the engine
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

    internal ulong Handle { get; private set; } // how the engine names this script

    internal void Attach(Entity entity, ulong handle)
    {
        _entity = entity;
        Handle = handle;
    }

    /// <summary>Each time the script turns on: it's enabled and its object is active. The first time, before
    /// OnStart.</summary>
    public virtual void OnEnable() { }

    /// <summary>Once, the first time the script is on, before its first update: when Play starts, when the object
    /// is spawned or activated, or when the script is added.</summary>
    public virtual void OnStart() { }

    /// <summary>Every frame, before physics; dt in seconds.</summary>
    public virtual void OnUpdate(float dt) { }

    /// <summary>Before each physics step; `step` is always 1/60 s, whatever the frame rate. For forces and
    /// movement that must behave the same on every machine.</summary>
    public virtual void OnFixedUpdate(float step) { }

    /// <summary>Every frame after physics and every OnUpdate; for cameras and anything that follows.</summary>
    public virtual void OnLateUpdate(float dt) { }

    /// <summary>Each time the script turns off, including just before it's destroyed.</summary>
    public virtual void OnDisable() { }

    /// <summary>The script was removed or its object destroyed (only if it was ever on). Not called when Play
    /// stops.</summary>
    public virtual void OnDestroy() { }

    /// <summary>A trigger collider started overlapping (on either side).</summary>
    public virtual void OnTriggerEnter(Entity other) { }

    /// <summary>A trigger collider stopped overlapping.</summary>
    public virtual void OnTriggerExit(Entity other) { }

    /// <summary>Two solid colliders started touching.</summary>
    public virtual void OnCollisionEnter(Entity other) { }

    /// <summary>Two solid colliders stopped touching.</summary>
    public virtual void OnCollisionExit(Entity other) { }

    /// <summary>A scene was loaded (Scene.Load or Scene.LoadAdditive), after its scripts started: `path` is its
    /// asset path.</summary>
    public virtual void OnSceneLoaded(string path) { }
    /// <summary>The object's Animator 2D reached a clip's event (M3-G step 18): `name` as the clip names it.</summary>
    public virtual void OnAnimationEvent(string name) { }

    /// <summary>The object's name (a shortcut for Entity.Name).</summary>
    public string Name { get => Entity.Name; set => Entity.Name = value; }

    /// <summary>The object's position in world space (a shortcut for Entity.Position).</summary>
    public Vector3 Position { get => Entity.Position; set => Entity.Position = value; }
}

/// <summary>Makes a private field a script property (public fields are already).</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class ExposeAttribute : Attribute { }

/// <summary>The range of a number the Inspector shows: a slider from Min to Max. It doesn't limit what code sets.
/// A Step of 0 takes any value (whole numbers for an int).</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class RangeAttribute(double min, double max, double step = 0) : Attribute
{
    /// <summary>The value at the slider's left end.</summary>
    public double Min { get; } = min;
    /// <summary>The value at its right end.</summary>
    public double Max { get; } = max;
    /// <summary>The slider stops only at multiples of this from Min on; 0 for any value.</summary>
    public double Step { get; } = step;
}

/// <summary>Keeps a public field out of the Inspector.</summary>
[AttributeUsage(AttributeTargets.Field)]
public sealed class HideAttribute : Attribute { }
