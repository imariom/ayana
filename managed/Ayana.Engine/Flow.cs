// What the copy of a script that runs while its Flow graph is watched calls (TODO 8.7, D-429). Not for scripts of one's own. The same as Lua's
// flow.at and flow.value, and C++'s flow::at and flow::value.

using System.Collections;
using System.ComponentModel;
using System.Globalization;
using System.Numerics;

namespace Ayana;

/// <summary>For the scripts of Flow graphs, while they're watched in the editor.</summary>
[EditorBrowsable(EditorBrowsableState.Never)]
public static unsafe class Flow
{
    /// <summary>The script came to this node.</summary>
    public static void At(Entity entity, string graph, int node)
    {
        using var g = new Utf8Text(graph, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* gp = g.Bytes) Api.Table->flow_at(Api.Context, (long)entity.Bits, new AyanaString(gp, (nuint)g.Bytes.Length), node);
    }

    /// <summary>What a node gave, which it gives back.</summary>
    public static T Value<T>(Entity entity, string graph, int node, string output, T value)
    {
        Value v = value switch
        {
            bool b => b,
            double d => d,
            float f => f,
            int i => i,
            long l => (double)l,
            string s => s,
            Vector3 p => p,
            Vector2 p => new Vector3(p, 0),
            Entity e => e,
            Vector4 c => string.Create(CultureInfo.InvariantCulture, $"{c.X:G3}, {c.Y:G3}, {c.Z:G3}, {c.W:G3}"),
            ICollection list => $"{list.Count} objects",
            _ => default,
        };
        using var g = new Utf8Text(graph, stackalloc byte[Utf8Text.StackBytes]);
        using var o = new Utf8Text(output, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(v.Text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* gp = g.Bytes) fixed (byte* op = o.Bytes) fixed (byte* tp = t.Bytes)
            Api.Table->flow_value(Api.Context, (long)entity.Bits, new AyanaString(gp, (nuint)g.Bytes.Length), node, new AyanaString(op, (nuint)o.Bytes.Length),
                                  (int)v.Type, v.Number, v.Vector, (long)v.EntityBits, new AyanaString(tp, (nuint)t.Bytes.Length));
        return value;
    }
}
