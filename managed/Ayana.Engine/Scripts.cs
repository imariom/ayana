// Scripts finding each other (D-097). C# scripts find C# scripts: the engine knows which are on an object, in
// the order of its list, and the runtime (which holds the objects) turns its handles into them.

using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;

namespace Ayana;

/// <summary>The runtime's side: the script object behind an engine handle.</summary>
internal static class ScriptObjects
{
    internal static Func<ulong, Behaviour?> Find = static _ => null;
}

public readonly unsafe partial struct Entity
{
    const int CSharpScripts = 1; // scene::ScriptLanguage::CSharp

    /// <summary>The object's first C# script that is a T (its class, a base class or an interface), or null.
    /// Switched-off scripts count too.</summary>
    public T? GetScript<T>() where T : class
    {
        for (int i = 0; ScriptHandle(i) is var handle && handle != 0; ++i)
            if (ScriptObjects.Find(handle) is T script) return script;
        return null;
    }

    /// <summary>Whether the object has a C# script that is a T; `script` is the first.</summary>
    public bool TryGetScript<T>([NotNullWhen(true)] out T? script) where T : class
    {
        script = GetScript<T>();
        return script != null;
    }

    /// <summary>Every C# script on the object that is a T, in the order of its list.</summary>
    public IReadOnlyList<T> GetScripts<T>() where T : class
    {
        var found = new List<T>();
        for (int i = 0; ScriptHandle(i) is var handle && handle != 0; ++i)
            if (ScriptObjects.Find(handle) is T script) found.Add(script);
        return found;
    }

    /// <summary>Adds a T to the end of the object's scripts. It starts at once (on an inactive object: when the
    /// object is activated). Null if it couldn't be created.</summary>
    public T? AddScript<T>() where T : Behaviour
    {
        using var name = new Utf8Text(typeof(T).Name, stackalloc byte[Utf8Text.StackBytes]);
        long handle;
        fixed (byte* p = name.Bytes)
            handle = Api.Table->entity_add_script(Api.Context, this, CSharpScripts, new AyanaString(p, (nuint)name.Bytes.Length));
        Api.CheckError();
        return handle != 0 ? ScriptObjects.Find((ulong)handle) as T : null;
    }

    /// <summary>Removes one of the object's C# scripts: OnDisable at once, OnDestroy after the current
    /// callbacks. True if the object had it.</summary>
    public bool RemoveScript(Behaviour script)
    {
        ArgumentNullException.ThrowIfNull(script);
        var removed = Api.Table->entity_remove_script(Api.Context, this, (long)script.Handle);
        Api.CheckError();
        return removed != 0;
    }

    ulong ScriptHandle(int index)
    {
        long handle = Api.Table->entity_script_handle(Api.Context, this, CSharpScripts, index);
        Api.CheckError();
        return (ulong)handle;
    }
}
