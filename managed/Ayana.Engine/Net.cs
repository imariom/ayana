// Net.Set, Get, Send, SendTo, SendAll, SetInput and Input (D-401): any Value, on the Internal net_put and net_take; the rest of Net (Host, Join,
// IsHost, Player, Mine, ...) is generated. The same as Lua's net.set and C++'s net::set.
//
//     if (Net.IsHost()) Net.Set(Entity, "health", 70);
//     double health = Net.Get(Entity, "health", 100).AsNumber;
//     Events.On("net:open", door => ...);   Net.Send("open", door);

using System.Numerics;

namespace Ayana;

/// <summary>Multiplayer: hosting and joining a game, whose object is what, shared values, and messages between the players.</summary>
public static unsafe partial class Net
{
    static void Put(int what, ulong entity, int player, string name, Value value)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(value.Text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes) fixed (byte* tp = t.Bytes)
        {
            Api.Table->net_put(Api.Context, what, (long)entity, player, new AyanaString(np, (nuint)n.Bytes.Length), (int)value.Type, value.Number,
                               value.Vector, (long)value.EntityBits, new AyanaString(tp, (nuint)t.Bytes.Length));
            Api.CheckError();
        }
    }

    static Value Take(int what, Entity entity, string name, Value fallback)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            int kind = Api.Table->net_take(Api.Context, what, (long)entity.Bits, new AyanaString(np, (nuint)n.Bytes.Length));
            Api.CheckError();
            if (kind == 0) return fallback;
            double number = Api.Table->net_taken_number(Api.Context);
            Vector3 vector = Api.Table->net_taken_vector(Api.Context);
            string text = Api.Table->net_taken_text(Api.Context).ToString();
            return Value.From(kind, number, vector, 0, text);
        }
    }

    /// <summary>Gives a value to an object with a Network Object, which every player sees: health, a name. The host's does; elsewhere nothing
    /// happens. Nil takes it away.</summary>
    public static void Set(Entity entity, string name, Value value) => Put(0, entity.Bits, 0, name, value);

    /// <summary>An object's shared value, or `fallback` (Nil) if there's none.</summary>
    public static Value Get(Entity entity, string name, Value fallback = default) => Take(0, entity, name, fallback);

    /// <summary>Tells the host something. There, Events.On("net:" + name, ...) hears it, and Net.Sender() is who said it.</summary>
    public static void Send(string name, Value value = default) => Put(1, 0, 0, name, value);

    /// <summary>Tells one player something: Events.On("net:" + name, ...) there. Only the host can.</summary>
    public static void SendTo(int player, string name, Value value = default) => Put(2, 0, player, name, value);

    /// <summary>Tells everyone something, the host too. Only the host can.</summary>
    public static void SendAll(string name, Value value = default) => Put(3, 0, 0, name, value);

    /// <summary>Gives the host more of this player's input than keys and actions: where they look, say. Read it with Input.</summary>
    public static void SetInput(string name, Value value) => Put(4, 0, 0, name, value);

    /// <summary>What the player whose object it is gave with SetInput, the same at the host as for the player, or `fallback`.</summary>
    public static Value Input(Entity entity, string name, Value fallback = default) => Take(4, entity, name, fallback);
}
