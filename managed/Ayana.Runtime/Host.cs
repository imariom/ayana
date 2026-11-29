// The entry points the engine's .NET host calls (engine/scripting/dotnet, D-056). Every method here is
// [UnmanagedCallersOnly]: native code calls it through a function pointer, and no exception may escape
// (an escaping exception would end the process), so each one catches and reports through the Console.

using System;
using System.Globalization;
using System.Runtime.InteropServices;

namespace Ayana.Runtime;

/// <summary>Entry points the engine calls through hostfxr; see the file header.</summary>
public static unsafe class Host
{
    /// <summary>Connects C# to the engine: the function table and the context every call takes. Returns 0, or
    /// -1 if the table is older than these bindings.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_initialize")]
    public static int Initialize(AyanaApi* api, nint context)
    {
        if (api == null || api->Version != Api.Version || api->Size < (uint)sizeof(AyanaApi))
            return -1;
        Api.Table = api;
        Api.Context = context;
        // Scripts format numbers the same on every machine (playtest reports, saves): "0.5", not "0,5". Code that
        // wants the user's locale passes a CultureInfo explicitly.
        CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.DefaultThreadCurrentUICulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        return 0;
    }

    /// <summary>A round trip for the host's test: renames the entity to "&lt;name&gt; (C#)" through the API, writes
    /// to the Console, and returns the new name's length; -1 when an engine call failed.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_ping")]
    public static int Ping(ulong entity)
    {
        try
        {
            var e = new Entity(entity);
            e.Name = e.Name + " (C#)";
            Engine.Print($"Hello from C#: {e.Name} at {e.Position} (.NET {Environment.Version})");
            return e.Name.Length;
        }
        catch (Exception ex)
        {
            Report(ex);
            return -1;
        }
    }

    internal static void Report(Exception ex)
    {
        string text = $"C#: {ex.GetType().Name}: {ex.Message}";
        if (Api.Table == null)
        {
            Console.Error.WriteLine(text); // not connected to the engine yet
            return;
        }
        try { Engine.Warn(text); }
        catch { Console.Error.WriteLine(text); }
    }
}
