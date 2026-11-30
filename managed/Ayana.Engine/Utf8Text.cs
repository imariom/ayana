// Text on its way to the engine (D-098).

using System;
using System.Buffers;
using System.Text;

namespace Ayana;

/// <summary>A string as UTF-8 for one engine call, without leaving garbage: in the caller's stack buffer when it
/// fits, else in a buffer from the shared pool.</summary>
internal ref struct Utf8Text
{
    public const int StackBytes = 256;
    byte[]? _rented;
    public readonly ReadOnlySpan<byte> Bytes;

    public Utf8Text(string text, Span<byte> stack)
    {
        ArgumentNullException.ThrowIfNull(text);
        Span<byte> target = stack;
        // A char is at most 3 bytes of UTF-8, so most strings need no counting.
        if (text.Length > stack.Length / 3)
        {
            int length = Encoding.UTF8.GetByteCount(text);
            if (length > stack.Length) target = _rented = ArrayPool<byte>.Shared.Rent(length);
        }
        Bytes = target[..Encoding.UTF8.GetBytes(text, target)];
    }

    public void Dispose()
    {
        if (_rented == null) return;
        ArrayPool<byte>.Shared.Return(_rented);
        _rented = null;
    }
}
