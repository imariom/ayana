// Timers and events in C# (M3-G step 4, D-170, D-176): the engine keeps the timers and handlers (the Internal
// timer_* and events_* functions) and calls the owning script back through the runtime's ayana_invoke; the
// delegates live here, under the id the engine gave them. Lua has timer.* and events.*, C++ timer:: and events::.
//
//     Timers.After(2, () => Engine.Print("two seconds of game time later"));
//     var tick = Timers.Every(0.5, Blink);
//     tick.Cancel();
//
//     Events.On("coin", value => score += (int)value.AsNumber);
//     Events.Emit("coin", 10);
//
// `Timers`, not `Timer`: game projects import System.Threading, which has a Timer of its own.

using System;
using System.Collections.Generic;
using System.Numerics;
using System.Runtime.CompilerServices;

namespace Ayana;

/// <summary>A value an event carries, between scripts of every language: nothing, a bool, a number, a string, a
/// vector or an entity. Converts from each of those.</summary>
public readonly struct Value
{
    /// <summary>What the value is.</summary>
    public enum Kind
    {
        /// <summary>No value.</summary>
        Nil = 0,
        /// <summary>A bool.</summary>
        Bool = 1,
        /// <summary>A number.</summary>
        Number = 2,
        /// <summary>A string.</summary>
        String = 3,
        /// <summary>A vector.</summary>
        Vector = 4,
        /// <summary>An entity.</summary>
        Entity = 5,
    }

    readonly double _number;
    readonly Vector3 _vector;
    readonly ulong _entity;
    readonly string? _text;

    /// <summary>What the value is: `Kind.Nil` for an event emitted without one.</summary>
    public Kind Type { get; }

    Value(Kind kind, double number = 0, Vector3 vector = default, ulong entity = 0, string? text = null)
    {
        Type = kind;
        _number = number;
        _vector = vector;
        _entity = entity;
        _text = text;
    }

    /// <summary>No value.</summary>
    public static readonly Value Nil = default;

    /// <summary>True when there is no value.</summary>
    public bool IsNil => Type == Kind.Nil;
    /// <summary>The bool, or false.</summary>
    public bool AsBool => Type == Kind.Bool && _number != 0;
    /// <summary>The number, or 0.</summary>
    public double AsNumber => Type == Kind.Number ? _number : 0;
    /// <summary>The string, or "".</summary>
    public string AsString => Type == Kind.String ? _text ?? "" : "";
    /// <summary>The vector, or zero.</summary>
    public Vector3 AsVector => Type == Kind.Vector ? _vector : Vector3.Zero;
    /// <summary>The entity, or null.</summary>
    public Entity? AsEntity => Type == Kind.Entity ? new Entity(_entity) : null;

    /// <summary>A bool value.</summary>
    public static implicit operator Value(bool b) => new(Kind.Bool, b ? 1 : 0);
    /// <summary>A number value.</summary>
    public static implicit operator Value(double d) => new(Kind.Number, d);
    /// <summary>A number value.</summary>
    public static implicit operator Value(float f) => new(Kind.Number, f);
    /// <summary>A number value.</summary>
    public static implicit operator Value(int i) => new(Kind.Number, i);
    /// <summary>A string value (null: no value).</summary>
    public static implicit operator Value(string? s) => s == null ? Nil : new(Kind.String, text: s);
    /// <summary>A vector value.</summary>
    public static implicit operator Value(Vector3 v) => new(Kind.Vector, vector: v);
    /// <summary>An entity value.</summary>
    public static implicit operator Value(Entity e) => new(Kind.Entity, entity: e.Bits);

    internal static Value From(int kind, double number, Vector3 vector, ulong entity, string? text) =>
        new((Kind)kind, number, vector, entity, text);

    internal double Number => _number;
    internal Vector3 Vector => _vector;
    internal ulong EntityBits => _entity;
    internal string Text => _text ?? "";

    /// <summary>The value as text, as Lua would print it.</summary>
    public override string ToString() => Type switch
    {
        Kind.Bool => AsBool ? "true" : "false",
        Kind.Number => _number.ToString(System.Globalization.CultureInfo.InvariantCulture),
        Kind.String => AsString,
        Kind.Vector => _vector.ToString(),
        Kind.Entity => $"Entity({_entity})",
        _ => "nil",
    };
}

/// <summary>A timer from Timers.After or Timers.Every.</summary>
public readonly struct TimerHandle
{
    internal readonly long Id;
    internal TimerHandle(long id) => Id = id;
    /// <summary>Stops the timer. True if it was still waiting.</summary>
    public bool Cancel() => Timers.Cancel(this);
}

/// <summary>An event handler from Events.On.</summary>
public readonly struct EventSubscription
{
    internal readonly long Id;
    internal EventSubscription(long id) => Id = id;
    /// <summary>Stops the handler. True if it was still on.</summary>
    public bool Off() => Events.Off(this);
}

/// <summary>The runtime's side: the delegates behind the engine's ids, and the script that owns them.</summary>
internal static class Callbacks
{
    /// <summary>The script whose code is running (set by the runtime); 0 outside a script.</summary>
    internal static Func<ulong> CurrentScript = static () => 0;

    static readonly Dictionary<long, (ulong Owner, Delegate Fn)> s_map = new();

    internal static ulong Owner(string what)
    {
        ulong owner = CurrentScript();
        if (owner == 0)
            throw new ScriptException($"{what}: only a script can do this (from its callbacks, or code they call)");
        return owner;
    }

    internal static void Add(long id, ulong owner, Delegate fn) => s_map[id] = (owner, fn);
    internal static void Forget(long id) => s_map.Remove(id);

    internal static void ForgetOwner(ulong owner)
    {
        var gone = new List<long>();
        foreach (var (id, entry) in s_map)
            if (entry.Owner == owner) gone.Add(id);
        foreach (long id in gone) s_map.Remove(id);
    }

    internal static void Clear() => s_map.Clear();

    /// <summary>The delegate under `id` if `owner` has it.</summary>
    internal static Delegate? Find(long id, ulong owner) =>
        s_map.TryGetValue(id, out var entry) && entry.Owner == owner ? entry.Fn : null;
}

/// <summary>Timers on game time: they slow with Game.SetTimeScale and stop while the game is paused. A timer
/// belongs to the script that starts it and ends with it.</summary>
public static unsafe class Timers
{
    /// <summary>Calls `fn` once, `seconds` of game time from now (0: at the start of the next frame).</summary>
    public static TimerHandle After(double seconds, Action fn) => Start(seconds, false, fn, "Timers.After");

    /// <summary>Calls `fn` every `seconds` of game time, at most once a frame, until cancelled.</summary>
    public static TimerHandle Every(double seconds, Action fn) => Start(seconds, true, fn, "Timers.Every");

    /// <summary>Calls `fn` at the start of the update `frames` frames from now (1: the next one), whatever the
    /// time scale, paused or not.</summary>
    public static TimerHandle Frames(int frames, Action fn)
    {
        ArgumentNullException.ThrowIfNull(fn);
        ulong owner = Callbacks.Owner("Timers.Frames");
        long id = Api.Table->timer_frames(Api.Context, (long)owner, frames, 0);
        Api.CheckError();
        Callbacks.Add(id, owner, fn);
        return new TimerHandle(id);
    }

    /// <summary>Stops a timer. True if it was still waiting.</summary>
    public static bool Cancel(TimerHandle timer)
    {
        if (timer.Id == 0) return false;
        Callbacks.Forget(timer.Id);
        var r = Api.Table->timer_cancel(Api.Context, timer.Id);
        Api.CheckError();
        return r != 0;
    }

    internal static TimerHandle Start(double seconds, bool repeat, Action fn, string what)
    {
        ArgumentNullException.ThrowIfNull(fn);
        ulong owner = Callbacks.Owner(what);
        long id = Api.Table->timer_start(Api.Context, (long)owner, seconds, repeat ? (byte)1 : (byte)0, 0);
        Api.CheckError();
        Callbacks.Add(id, owner, fn);
        return new TimerHandle(id);
    }
}

/// <summary>Events by name, between scripts of every language. A handler belongs to the script that adds it and
/// ends with it.</summary>
public static unsafe class Events
{
    /// <summary>Calls `fn(value)` whenever `name` is emitted, until Off.</summary>
    public static EventSubscription On(string name, Action<Value> fn) => Add(name, fn);

    /// <summary>Calls `fn` whenever `name` is emitted, until Off.</summary>
    public static EventSubscription On(string name, Action fn) => Add(name, fn);

    /// <summary>Stops a handler. True if it was still on.</summary>
    public static bool Off(EventSubscription handler)
    {
        if (handler.Id == 0) return false;
        Callbacks.Forget(handler.Id);
        var r = Api.Table->events_off(Api.Context, handler.Id);
        Api.CheckError();
        return r != 0;
    }

    /// <summary>Calls every handler of `name` now, in the order they were added, in every language. Returns how
    /// many ran.</summary>
    public static int Emit(string name, Value value = default)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(value.Text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes) fixed (byte* tp = t.Bytes)
        {
            int ran = Api.Table->events_emit(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length), (int)value.Type,
                                             value.Number, value.Vector, new Entity(value.EntityBits),
                                             new AyanaString(tp, (nuint)t.Bytes.Length));
            Api.CheckError();
            return ran;
        }
    }

    static EventSubscription Add(string name, Delegate fn)
    {
        ArgumentNullException.ThrowIfNull(fn);
        ulong owner = Callbacks.Owner("Events.On");
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        long id;
        fixed (byte* np = n.Bytes)
            id = Api.Table->events_on(Api.Context, (long)owner, new AyanaString(np, (nuint)n.Bytes.Length), 0);
        Api.CheckError();
        Callbacks.Add(id, owner, fn);
        return new EventSubscription(id);
    }
}

/// <summary>Waiting in async methods, on the game loop (M3-G step 5): `await Wait.Seconds(1.5)`. The code after it
/// continues on the game's thread at the start of an update, in the same order as Lua's run() and wait(); what is
/// still waiting when its script goes never continues.</summary>
public static class Wait
{
    /// <summary>Waits `seconds` of game time (0: until the next frame). Game time slows with Game.SetTimeScale and
    /// stops while paused.</summary>
    public static WaitFor Seconds(double seconds)
    {
        if (!(seconds >= 0)) throw new ArgumentOutOfRangeException(nameof(seconds), seconds, "Wait.Seconds: 0 or more");
        return new WaitFor(WaitFor.Mode.Seconds, seconds, 0, null);
    }

    /// <summary>Waits `frames` updates (1: the next one), whatever the time scale.</summary>
    public static WaitFor Frames(int frames)
    {
        if (frames < 1) throw new ArgumentOutOfRangeException(nameof(frames), frames, "Wait.Frames: 1 or more");
        return new WaitFor(WaitFor.Mode.Frames, 0, frames, null);
    }

    /// <summary>Waits until `condition()` is true, checking at the start of each update; not at all if it already
    /// is.</summary>
    public static WaitFor Until(Func<bool> condition)
    {
        ArgumentNullException.ThrowIfNull(condition);
        return new WaitFor(WaitFor.Mode.Until, 0, 0, condition);
    }
}

/// <summary>What Wait returns: something to await.</summary>
public readonly struct WaitFor
{
    internal enum Mode { Seconds, Frames, Until }

    readonly Mode _mode;
    readonly double _seconds;
    readonly int _frames;
    readonly Func<bool>? _until;

    internal WaitFor(Mode mode, double seconds, int frames, Func<bool>? until)
    {
        _mode = mode;
        _seconds = seconds;
        _frames = frames;
        _until = until;
    }

    /// <summary>For `await`.</summary>
    public Awaiter GetAwaiter() => new(this);

    // Continues the awaiting code from an engine timer, inside the script's callback.
    void Schedule(Action continuation)
    {
        switch (_mode)
        {
            case Mode.Seconds: Timers.Start(_seconds, false, continuation, "Wait.Seconds"); break;
            case Mode.Frames: Timers.Frames(_frames, continuation); break;
            default:
                Func<bool> until = _until!;
                Timers.Frames(1, () =>
                {
                    if (until()) continuation();
                    else new WaitFor(Mode.Until, 0, 0, until).Schedule(continuation);
                });
                break;
        }
    }

    /// <summary>For `await`.</summary>
    public readonly struct Awaiter : INotifyCompletion
    {
        readonly WaitFor _wait;
        internal Awaiter(WaitFor wait) => _wait = wait;
        /// <summary>True when there's nothing to wait for (Wait.Until with a condition that is already true).</summary>
        public bool IsCompleted => _wait._mode == Mode.Until && _wait._until!();
        /// <summary>For `await`.</summary>
        public void OnCompleted(Action continuation) => _wait.Schedule(continuation);
        /// <summary>For `await`.</summary>
        public void GetResult() { }
    }
}
