// Ai.Set and Ai.Get (D-411): any Value of an object's Behavior Tree, on the Internal ai_put and ai_take; the rest of Ai (Step, Finish, Restart,
// Stop) is generated. The same as Lua's ai.set and C++'s ai::set.
//
//     Ai.Set(Entity, "alarm", true);
//     if (Ai.Get(Entity, "alarm").AsBool) ...

using System.Numerics;

namespace Ayana;

/// <summary>Behavior trees: their values, and the steps that scripts do for them.</summary>
public static unsafe partial class Ai
{
    /// <summary>Changes one of the values of the object's Behavior Tree.</summary>
    public static void Set(Entity entity, string name, Value value)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(value.Text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes) fixed (byte* tp = t.Bytes)
        {
            Api.Table->ai_put(Api.Context, (long)entity.Bits, new AyanaString(np, (nuint)n.Bytes.Length), (int)value.Type, value.Number, value.Vector,
                              (long)value.EntityBits, new AyanaString(tp, (nuint)t.Bytes.Length));
            Api.CheckError();
        }
    }

    /// <summary>One of the values of the object's Behavior Tree. Nil: none, or an object that's gone.</summary>
    public static Value Get(Entity entity, string name)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            int kind = Api.Table->ai_take(Api.Context, (long)entity.Bits, new AyanaString(np, (nuint)n.Bytes.Length));
            Api.CheckError();
            if (kind == 0) return default;
            double number = Api.Table->net_taken_number(Api.Context);
            Vector3 vector = Api.Table->net_taken_vector(Api.Context);
            ulong bits = (ulong)Api.Table->ai_taken_entity(Api.Context);
            string text = Api.Table->net_taken_text(Api.Context).ToString();
            return Value.From(kind, number, vector, bits, text);
        }
    }
}
