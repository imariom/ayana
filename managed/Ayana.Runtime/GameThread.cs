// Where C# code continues after an `await` (polish phase 2, D-092): on the game's thread, at the start of the next
// update. Without this, a continuation ran on a thread-pool thread, where the engine can't be called, and an
// exception in `async void` ended the process.

using System;
using System.Collections.Concurrent;
using System.Threading;

namespace Ayana.Runtime;

/// <summary>The synchronization context scripts run under. One per Play: closed when its scripts go, so what
/// was still waiting never runs against a stopped game.</summary>
sealed class GameThread : SynchronizationContext
{
    readonly record struct Work(SendOrPostCallback Callback, object? State, object? Owner);

    readonly ConcurrentQueue<Work> _queue = new();
    readonly int _thread = Environment.CurrentManagedThreadId;
    volatile bool _closed;

    /// <summary>The script whose code is running now: what it posts belongs to it.</summary>
    public object? Owner;

    public override void Post(SendOrPostCallback d, object? state)
    {
        // From the game's thread the owner is whoever is running; from others it can't be known.
        if (!_closed)
            _queue.Enqueue(new Work(d, state, Environment.CurrentManagedThreadId == _thread ? Owner : null));
    }

    public override void Send(SendOrPostCallback d, object? state)
    {
        if (Environment.CurrentManagedThreadId != _thread)
            throw new NotSupportedException("Ayana: work can't be sent to the game thread and waited for.");
        d(state);
    }

    public override SynchronizationContext CreateCopy() => this;

    /// <summary>Runs what was waiting when this was called (what it posts waits for the next time).</summary>
    public void Run(Action<object?, Action> run)
    {
        for (int n = _queue.Count; n > 0 && !_closed && _queue.TryDequeue(out Work work); --n)
            RunOne(run, work);
    }

    // Apart from the loop: a closure over its variable there would be made every frame, with nothing waiting.
    static void RunOne(Action<object?, Action> run, Work work) =>
        run(work.Owner, () => work.Callback(work.State));

    public void Close()
    {
        _closed = true;
        _queue.Clear();
    }
}
