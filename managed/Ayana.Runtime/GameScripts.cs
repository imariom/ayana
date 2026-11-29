// The C# script runtime (M3 step 8, D-057): loads the game assembly (Game.dll, built from the project's .cs
// files) into a collectible AssemblyLoadContext, describes its Behaviour classes for the Inspector, and creates
// and runs their instances. The engine drives it through the [UnmanagedCallersOnly] methods below
// (engine/scripting/dotnet/CSharpScripts.cpp); nothing here may let an exception escape.
//
// Text crosses the boundary as UTF-8: the engine passes byte pointers, results are allocated here and released
// with FreeText.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Numerics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;

namespace Ayana.Runtime;

/// <summary>The loaded game code and its running scripts.</summary>
public static unsafe class GameScripts
{
    sealed class GameContext : AssemblyLoadContext
    {
        public GameContext() : base("Game", isCollectible: true) { }
        // Ayana.Engine is the one the runtime uses (hostfxr loads the runtime into its own, isolated context), so
        // Behaviour is the same type everywhere; the framework comes from the default context.
        static readonly Assembly s_engine = typeof(Behaviour).Assembly;
        protected override Assembly? Load(AssemblyName name) =>
            name.Name == s_engine.GetName().Name ? s_engine : null;
    }

    sealed class Instance
    {
        public required Behaviour Script;
        public required ulong Entity;
        public bool Started;
        public bool Failed; // paused after an exception, until the game code is reloaded
    }

    static GameContext? s_context;
    static Assembly? s_game;
    static readonly Dictionary<string, Type> s_classes = new();
    static readonly List<Instance> s_instances = new();

    // --- Loading ---------------------------------------------------------------------------------------------

    /// <summary>Loads the game assembly (with its .pdb when there is one, for file and line in errors) and
    /// returns a description of its scripts; null (and an error in the Console) if it can't.
    /// Text: "class Name" lines, each followed by "prop name kind default" lines (kind: number, bool, string,
    /// vector; vectors as "x y z").</summary>
    [UnmanagedCallersOnly]
    public static byte* LoadGame(byte* pathUtf8)
    {
        try
        {
            DestroyAllScripts();
            Unload();
            string path = Utf8(pathUtf8);
            var context = new GameContext();
            using (var dll = File.OpenRead(path))
            {
                string pdb = Path.ChangeExtension(path, ".pdb");
                using var symbols = File.Exists(pdb) ? File.OpenRead(pdb) : null;
                s_game = context.LoadFromStream(dll, symbols); // from bytes: the file stays free for the next build
            }
            s_context = context;
            foreach (Type t in s_game.GetTypes())
                if (t.IsClass && !t.IsAbstract && typeof(Behaviour).IsAssignableFrom(t))
                    s_classes[t.Name] = t;
            return Text(Describe());
        }
        catch (ReflectionTypeLoadException ex)
        {
            foreach (Exception? inner in ex.LoaderExceptions)
                if (inner != null) Host.Report(inner);
            return null;
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return null;
        }
    }

    /// <summary>Releases text returned by this class.</summary>
    [UnmanagedCallersOnly]
    public static void FreeText(byte* text) => Marshal.FreeCoTaskMem((nint)text);

    static string Describe()
    {
        var sb = new StringBuilder();
        foreach (var (name, type) in s_classes)
        {
            sb.Append("class ").Append(name).Append('\n');
            object? defaults = null;
            try { defaults = Activator.CreateInstance(type); } catch { /* a constructor that needs the engine */ }
            foreach (FieldInfo f in Properties(type))
            {
                string? kind = KindOf(f.FieldType);
                if (kind == null) continue;
                sb.Append("prop ").Append(f.Name).Append(' ').Append(kind).Append(' ')
                  .Append(Format(defaults != null ? f.GetValue(defaults) : null)).Append('\n');
            }
        }
        return sb.ToString();
    }

    static IEnumerable<FieldInfo> Properties(Type type)
    {
        foreach (FieldInfo f in type.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
        {
            if (f.IsInitOnly || f.IsLiteral || f.IsDefined(typeof(HideAttribute))) continue;
            if (!f.IsPublic && !f.IsDefined(typeof(ExposeAttribute))) continue;
            if (KindOf(f.FieldType) != null) yield return f;
        }
    }

    static string? KindOf(Type t) =>
        t == typeof(float) || t == typeof(double) || t == typeof(int) ? "number"
        : t == typeof(bool) ? "bool"
        : t == typeof(string) ? "string"
        : t == typeof(Vector3) || t == typeof(Vector2) ? "vector"
        : null;

    static string Format(object? v) => v switch
    {
        null => "",
        float f => f.ToString("R", CultureInfo.InvariantCulture),
        double d => d.ToString("R", CultureInfo.InvariantCulture),
        int i => i.ToString(CultureInfo.InvariantCulture),
        bool b => b ? "true" : "false",
        string s => s.Replace('\n', ' '),
        Vector3 v3 => FormattableString.Invariant($"{v3.X} {v3.Y} {v3.Z}"),
        Vector2 v2 => FormattableString.Invariant($"{v2.X} {v2.Y} 0"),
        _ => "",
    };

    static void Assign(FieldInfo f, object target, string value)
    {
        var inv = CultureInfo.InvariantCulture;
        Type t = f.FieldType;
        if (t == typeof(float)) f.SetValue(target, float.Parse(value, inv));
        else if (t == typeof(double)) f.SetValue(target, double.Parse(value, inv));
        else if (t == typeof(int)) f.SetValue(target, (int)Math.Round(double.Parse(value, inv)));
        else if (t == typeof(bool)) f.SetValue(target, value == "true");
        else if (t == typeof(string)) f.SetValue(target, value);
        else if (t == typeof(Vector3) || t == typeof(Vector2))
        {
            string[] p = value.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            float x = p.Length > 0 ? float.Parse(p[0], inv) : 0, y = p.Length > 1 ? float.Parse(p[1], inv) : 0,
                  z = p.Length > 2 ? float.Parse(p[2], inv) : 0;
            f.SetValue(target, t == typeof(Vector3) ? new Vector3(x, y, z) : new Vector2(x, y));
        }
    }

    // --- Instances -------------------------------------------------------------------------------------------

    /// <summary>Creates a script instance on an entity: `overrides` are "name\tvalue" lines (the object's
    /// Inspector values). Returns 0, or -1 for an unknown class (reported).</summary>
    [UnmanagedCallersOnly]
    public static int Create(ulong entity, byte* classUtf8, byte* overridesUtf8)
    {
        try
        {
            string name = Utf8(classUtf8);
            if (!s_classes.TryGetValue(name, out Type? type))
            {
                Engine.Warn($"C#: no script class '{name}' (on '{new Entity(entity).Name}')");
                return -1;
            }
            var script = (Behaviour)Activator.CreateInstance(type)!;
            script.Attach(new Entity(entity));
            var fields = new Dictionary<string, FieldInfo>();
            foreach (FieldInfo f in Properties(type)) fields[f.Name] = f;
            foreach (string line in Utf8(overridesUtf8).Split('\n', StringSplitOptions.RemoveEmptyEntries))
            {
                int tab = line.IndexOf('\t');
                if (tab > 0 && fields.TryGetValue(line[..tab], out FieldInfo? f))
                {
                    try { Assign(f, script, line[(tab + 1)..]); }
                    catch (FormatException) { Engine.Warn($"C#: {name}.{f.Name}: can't use the value '{line[(tab + 1)..]}'"); }
                }
            }
            s_instances.Add(new Instance { Script = script, Entity = entity });
            return 0;
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return -1;
        }
    }

    /// <summary>Calls OnStart on every instance that hasn't started yet (in creation order).</summary>
    [UnmanagedCallersOnly]
    public static void StartAll()
    {
        for (int i = 0; i < s_instances.Count; ++i)
        {
            Instance inst = s_instances[i];
            if (inst.Started) continue;
            inst.Started = true;
            Run(inst, static s => s.OnStart());
        }
    }

    /// <summary>OnUpdate on every running instance whose object is active.</summary>
    [UnmanagedCallersOnly]
    public static void UpdateAll(float dt)
    {
        int count = s_instances.Count; // scripts spawned during the update start next frame
        for (int i = 0; i < count && i < s_instances.Count; ++i)
        {
            Instance inst = s_instances[i];
            if (!inst.Started || inst.Failed) continue;
            bool active;
            try { active = inst.Script.Entity.Active; } catch (ScriptException) { continue; }
            if (active) Run(inst, s => s.OnUpdate(dt));
        }
    }

    /// <summary>A physics event for the scripts on `entity`: 0 trigger enter, 1 trigger exit, 2 collision
    /// enter, 3 collision exit.</summary>
    [UnmanagedCallersOnly]
    public static void PhysicsEvent(ulong entity, ulong other, int kind)
    {
        var o = new Entity(other);
        for (int i = 0; i < s_instances.Count; ++i)
        {
            Instance inst = s_instances[i];
            if (inst.Entity != entity || !inst.Started || inst.Failed) continue;
            switch (kind)
            {
                case 0: Run(inst, s => s.OnTriggerEnter(o)); break;
                case 1: Run(inst, s => s.OnTriggerExit(o)); break;
                case 2: Run(inst, s => s.OnCollisionEnter(o)); break;
                default: Run(inst, s => s.OnCollisionExit(o)); break;
            }
        }
    }

    /// <summary>The object is being destroyed: its scripts go.</summary>
    [UnmanagedCallersOnly]
    public static void EntityDestroyed(ulong entity) => s_instances.RemoveAll(i => i.Entity == entity);

    /// <summary>Every script goes (Stop).</summary>
    [UnmanagedCallersOnly]
    public static void DestroyAll() => DestroyAllScripts();

    /// <summary>How many instances exist (tests).</summary>
    [UnmanagedCallersOnly]
    public static int InstanceCount() => s_instances.Count;

    static void DestroyAllScripts() => s_instances.Clear();

    static void Unload()
    {
        s_classes.Clear();
        s_game = null;
        s_context?.Unload(); // collected once nothing references the old code
        s_context = null;
    }

    // Runs a callback; an exception is reported where it happened and pauses that script.
    static void Run(Instance inst, Action<Behaviour> callback)
    {
        try { callback(inst.Script); }
        catch (Exception ex)
        {
            inst.Failed = true;
            ReportAt(ex, inst);
        }
    }

    static void ReportAt(Exception ex, Instance inst)
    {
        string what = $"{ex.GetType().Name}: {ex.Message} (in {inst.Script.GetType().Name} on '{SafeName(inst.Entity)}'; " +
                      "paused until the scripts are rebuilt)";
        try
        {
            // The first stack frame with a source file (the game code, from its .pdb).
            foreach (StackFrame frame in new StackTrace(ex, true).GetFrames())
            {
                string? file = frame.GetFileName();
                if (string.IsNullOrEmpty(file)) continue;
                Engine.ErrorAt(file, frame.GetFileLineNumber(), what);
                return;
            }
            Engine.ErrorAt(inst.Script.GetType().Name + ".cs", 0, what);
        }
        catch (Exception) { Host.Report(ex); }
    }

    static string SafeName(ulong e)
    {
        try { return new Entity(e).Name; } catch (ScriptException) { return "destroyed"; }
    }

    // --- Text ------------------------------------------------------------------------------------------------

    static string Utf8(byte* s) => s == null ? "" : Marshal.PtrToStringUTF8((nint)s) ?? "";

    static byte* Text(string s) => (byte*)Marshal.StringToCoTaskMemUTF8(s);
}
