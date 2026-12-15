// Tween.To (M3-G step 12, D-184): a field of an object moves to a value over time, on the Internal tween_start; the
// rest of Tween (Stop, Finish, Running, StopAll by id or object) is generated. The same as Lua's tween.to and C++'s
// tween::to.
//
//     Tween.To(Entity, "position", new Vector3(4, 2, 0), 0.5, ease: "out");
//     Tween.To(coin, "SpriteRenderer.color.a", 0, 0.3, onDone: () => coin.Destroy());

using System;
using System.Numerics;

namespace Ayana;

/// <summary>A tween from Tween.To.</summary>
public readonly struct TweenHandle
{
    internal readonly long Id;
    internal TweenHandle(long id) => Id = id;
    /// <summary>Stops the tween where it is. True if it was still running.</summary>
    public bool Stop() => Tween.Stop(this);
    /// <summary>Jumps the tween to its end and calls its onDone now. True if it was still running.</summary>
    public bool Finish() => Tween.Finish(this);
    /// <summary>Whether the tween is still running (waiting out its delay counts).</summary>
    public bool Running => Tween.Running(Id);
}

/// <summary>Tweens: a field of an object ("position", "rotation", "scale", "scale.y", "SpriteRenderer.color.a",
/// any number or vector field of a component) goes to a value over game time, eased. A tween belongs to the script
/// that starts it and ends with it, or with its object.</summary>
public static unsafe partial class Tween
{
    /// <summary>Moves a number field (or one part of a vector: "position.x") to `value` over `seconds`. `ease`:
    /// linear, in, out, in_out, back, bounce or elastic. It starts after `delay`, plays `plays` times (0: forever),
    /// every other play backwards with `yoyo`, then calls `onDone`.</summary>
    public static TweenHandle To(Entity target, string field, float value, double seconds, string ease = "linear",
                                 double delay = 0, int plays = 1, bool yoyo = false, Action? onDone = null) =>
        Start(target, field, false, value, default, seconds, ease, delay, plays, yoyo, onDone);

    /// <summary>Moves a vector field ("position", "scale", "SpriteRenderer.color" keeps its alpha) to `value`;
    /// otherwise as the number overload.</summary>
    public static TweenHandle To(Entity target, string field, Vector3 value, double seconds, string ease = "linear",
                                 double delay = 0, int plays = 1, bool yoyo = false, Action? onDone = null) =>
        Start(target, field, true, 0, value, seconds, ease, delay, plays, yoyo, onDone);

    /// <summary>Stops a tween where it is. True if it was still running.</summary>
    public static bool Stop(TweenHandle tween)
    {
        Callbacks.Forget(tween.Id);
        return tween.Id != 0 && Stop(tween.Id);
    }

    /// <summary>Jumps a tween to its end and calls its onDone now. True if it was still running.</summary>
    public static bool Finish(TweenHandle tween) => tween.Id != 0 && Finish(tween.Id);

    static TweenHandle Start(Entity target, string field, bool isVector, double number, Vector3 vector, double seconds,
                             string ease, double delay, int plays, bool yoyo, Action? onDone)
    {
        ulong owner = Callbacks.Owner("Tween.To");
        using var f = new Utf8Text(field, stackalloc byte[Utf8Text.StackBytes]);
        using var e = new Utf8Text(ease, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* fp = f.Bytes) fixed (byte* ep = e.Bytes)
        {
            long id = Api.Table->tween_start(Api.Context, (long)owner, target, new AyanaString(fp, (nuint)f.Bytes.Length),
                                             isVector ? (byte)1 : (byte)0, number, vector, seconds,
                                             new AyanaString(ep, (nuint)e.Bytes.Length), delay, plays,
                                             yoyo ? (byte)1 : (byte)0, onDone != null ? 1 : 0);
            Api.CheckError();
            if (onDone != null && id != 0) Callbacks.Add(id, owner, onDone);
            return new TweenHandle(id);
        }
    }
}
