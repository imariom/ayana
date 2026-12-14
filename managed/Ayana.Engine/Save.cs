// Save.Set / Save.Get (M3-G step 8, D-180): any Value, on the Internal save_* functions; the rest of Save (Has,
// Remove, Flush, Write, Read, RemoveFile) is generated. The same as Lua's save.set / save.get and C++'s save::.
//
//     Save.Set("level", 3);
//     int level = (int)Save.Get("level", 1).AsNumber;
//     Save.Write("slot1", JsonSerializer.Serialize(state));

using System.Numerics;

namespace Ayana;

/// <summary>Save data: values by key (Set, Get, Has, Remove, Flush) and whole save files (Write, Read, RemoveFile),
/// kept per user by a shipped game and in the project's Library/SaveData by the editor.</summary>
public static unsafe partial class Save
{
    /// <summary>Saves a bool, number, string or vector under `key` (Nil removes it); it's written by Flush and when
    /// the game stops. An Entity can't be saved.</summary>
    public static void Set(string key, Value value)
    {
        using var k = new Utf8Text(key, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(value.Text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* kp = k.Bytes) fixed (byte* tp = t.Bytes)
        {
            Api.Table->save_set(Api.Context, new AyanaString(kp, (nuint)k.Bytes.Length), (int)value.Type, value.Number,
                                value.Vector, new AyanaString(tp, (nuint)t.Bytes.Length));
            Api.CheckError();
        }
    }

    /// <summary>The value saved under `key`, or `fallback` (Nil) if there's none.</summary>
    public static Value Get(string key, Value fallback = default)
    {
        using var k = new Utf8Text(key, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* kp = k.Bytes)
        {
            var name = new AyanaString(kp, (nuint)k.Bytes.Length);
            int kind = Api.Table->save_kind(Api.Context, name);
            Api.CheckError();
            if (kind == 0) return fallback;
            double number = Api.Table->save_number(Api.Context, name);
            Vector3 vector = Api.Table->save_vector(Api.Context, name);
            string text = Api.Table->save_text(Api.Context, name).ToString();
            Api.CheckError();
            return Value.From(kind, number, vector, 0, text);
        }
    }
}
