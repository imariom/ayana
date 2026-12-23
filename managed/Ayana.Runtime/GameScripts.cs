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
using System.Threading;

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
        public required ulong Handle; // how the engine names it
        public required Behaviour Script;
        public required ulong Entity;
        public bool Started;
        public bool Enabled; // on: OnEnable ran and OnDisable hasn't since
        public bool WasEnabled;
        public bool Failed; // paused after an exception, until the game code is reloaded
    }

    static GameContext? s_context;
    static readonly List<WeakReference> s_oldContexts = new(); // unloaded contexts, until collected (tests)
    static Assembly? s_game;
    static readonly Dictionary<string, Type> s_classes = new();
    static readonly Dictionary<ulong, Instance> s_instances = new(); // by handle; the engine decides the order
    static GameThread? s_gameThread; // where scripts' awaits continue (GameThread.cs)
    // Where a class's static constructor threw. .NET runs it once; later attempts rethrow without the stack.
    static readonly Dictionary<string, (string File, int Line)> s_brokenClasses = new();

    // --- Loading ---------------------------------------------------------------------------------------------

    /// <summary>Loads the game assembly (with its .pdb when there is one, for file and line in errors) and
    /// returns a description of its scripts; null (and an error in the Console) if it can't.
    /// Text: "class Name" lines, each followed by "prop name kind default" lines (kind: number, bool, string,
    /// vector; vectors as "x y z").</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_load_game")]
    public static byte* LoadGame(byte* pathUtf8)
    {
        try
        {
            DestroyAllScripts();
            Unload();
            s_context = LoadInto(Utf8(pathUtf8), out Assembly game);
            s_game = game;
            IndexClasses();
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

    /// <summary>NativeAOT (D-059): the game code is compiled into the same native library, so there's nothing to
    /// load: finds the "Game" assembly and describes it, like LoadGame. Hot reload isn't available.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_load_static_game")]
    public static byte* LoadStaticGame()
    {
        try
        {
            DestroyAllScripts();
            s_game = Assembly.Load(new AssemblyName("Game"));
            IndexClasses();
            return Text(Describe());
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return null;
        }
    }

    /// <summary>Releases text returned by this class.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_free_text")]
    public static void FreeText(byte* text) => Marshal.FreeCoTaskMem((nint)text);

    static string Describe()
    {
        var sb = new StringBuilder();
        foreach (var (name, type) in s_classes)
        {
            sb.Append("class ").Append(name).Append('\n');
            object? defaults = null;
            try { defaults = Activator.CreateInstance(type); }
            catch (Exception ex)
            {
                // A constructor that needs the engine, or a broken one: reported when an object uses it. A static
                // constructor only fails with its stack now, so remember where.
                if (UserLine(Unwrap(ex)) is { } at) s_brokenClasses[name] = at;
            }
            foreach (FieldInfo f in Properties(type))
            {
                string? kind = KindOf(f.FieldType);
                if (kind == null) continue;
                sb.Append("prop ").Append(f.Name).Append(' ').Append(kind).Append(' ')
                  .Append(Format(defaults != null ? f.GetValue(defaults) : null)).Append('\n');
                if (kind == "number" && f.GetCustomAttribute<RangeAttribute>() is { } range)
                {
                    double step = range.Step == 0 && f.FieldType == typeof(int) ? 1 : range.Step;
                    sb.Append(FormattableString.Invariant($"range {range.Min} {range.Max} {step}\n"));
                }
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

    /// <summary>Creates a script instance on an entity, known as `handle` from now on: `overrides` are
    /// "name\tvalue" lines (the entry's Inspector values). Returns 0, or -1 for an unknown class (reported).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_create")]
    public static int Create(ulong handle, ulong entity, byte* classUtf8, byte* overridesUtf8)
    {
        try
        {
            string name = Utf8(classUtf8);
            if (!s_classes.TryGetValue(name, out Type? type))
            {
                Engine.Warn($"C#: no script class '{name}' (on '{new Entity(entity).Name}')");
                return -1;
            }
            if (Construct(type, entity) is not Behaviour script) return -1;
            script.Attach(new Entity(entity), handle);
            AssignAll(script, Utf8(overridesUtf8));
            s_instances.Add(handle, new Instance { Handle = handle, Script = script, Entity = entity });
            return 0;
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return -1;
        }
    }

    // "name\tvalue" lines onto a script's fields.
    static void AssignAll(Behaviour script, string values)
    {
        var fields = new Dictionary<string, FieldInfo>();
        foreach (FieldInfo f in Properties(script.GetType())) fields[f.Name] = f;
        foreach (string line in values.Split('\n', StringSplitOptions.RemoveEmptyEntries))
        {
            int tab = line.IndexOf('\t');
            if (tab > 0 && fields.TryGetValue(line[..tab], out FieldInfo? f))
            {
                try { Assign(f, script, line[(tab + 1)..]); }
                catch (FormatException) { Engine.Warn($"C#: {script.GetType().Name}.{f.Name}: can't use the value '{line[(tab + 1)..]}'"); }
            }
        }
    }

    /// <summary>The Inspector changed a running script's properties: "name\tvalue" lines (D-317).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_set_properties")]
    public static void SetProperties(ulong handle, byte* valuesUtf8)
    {
        try
        {
            if (s_instances.TryGetValue(handle, out Instance? inst)) AssignAll(inst.Script, Utf8(valuesUtf8));
        }
        catch (Exception ex) { Host.Report(ex); }
    }

    /// <summary>What a running script's properties are now, for the Inspector: "name\tvalue" lines, or null.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_get_properties")]
    public static byte* GetProperties(ulong handle)
    {
        try
        {
            if (!s_instances.TryGetValue(handle, out Instance? inst)) return null;
            var sb = new StringBuilder();
            foreach (FieldInfo f in Properties(inst.Script.GetType()))
                sb.Append(f.Name).Append('\t').Append(Format(f.GetValue(inst.Script))).Append('\n');
            return Text(sb.ToString());
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return null;
        }
    }

    // A new script object, or null when its constructor (or the class's static one) threw: reported where it
    // happened, not as the reflection wrapper around it.
    static Behaviour? Construct(Type type, ulong entity)
    {
        SynchronizationContext? before = SynchronizationContext.Current;
        SynchronizationContext.SetSynchronizationContext(Context);
        try { return (Behaviour)Activator.CreateInstance(type)!; }
        catch (Exception ex)
        {
            ex = Unwrap(ex);
            ReportAt(ex, type.Name, $"creating {type.Name} for '{SafeName(entity)}'; the object runs without it");
            return null;
        }
        finally { SynchronizationContext.SetSynchronizationContext(before); }
    }

    static GameThread Context => s_gameThread ??= new GameThread();

    /// <summary>Switches a script on or off: OnEnable / OnDisable.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_set_enabled")]
    public static void SetEnabled(ulong handle, int on)
    {
        if (s_instances.TryGetValue(handle, out Instance? inst)) Switch(inst, on != 0);
    }

    /// <summary>Calls one phase on these scripts, in this order: 0 OnStart (enabled ones that haven't
    /// started), 1 OnUpdate, 2 OnFixedUpdate, 3 OnLateUpdate (started, enabled ones on active objects).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_run")]
    public static void Run(ulong* handles, int count, int phase, float dt)
    {
        for (int i = 0; i < count; ++i)
        {
            if (!s_instances.TryGetValue(handles[i], out Instance? inst) || !inst.Enabled || inst.Failed) continue;
            if (phase == 0)
            {
                if (inst.Started) continue;
                inst.Started = true;
            }
            else
            {
                if (!inst.Started) continue;
                bool active;
                try { active = inst.Script.Entity.Active; } catch (ScriptException) { continue; }
                if (!active) continue;
            }
            switch (phase)
            {
                case 0: Invoke(inst, static (s, _) => s.OnStart(), 0f); break;
                case 1: Invoke(inst, static (s, step) => s.OnUpdate(step), dt); break;
                case 2: Invoke(inst, static (s, step) => s.OnFixedUpdate(step), dt); break;
                default: Invoke(inst, static (s, step) => s.OnLateUpdate(step), dt); break;
            }
        }
    }

    /// <summary>Once a frame, before any OnUpdate: code waiting after an await continues.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_begin_update")]
    public static void BeginUpdate()
    {
        s_gameThread?.Run(static (owner, work) =>
        {
            if (owner is Instance inst)
            {
                if (!inst.Failed) Invoke(inst, _ => work());
                return;
            }
            try { work(); }
            catch (Exception ex) { ReportAt(ex, "script", "in code continuing after an await"); }
        });
        if (Api.TakeThreadViolation() is string violation) Engine.ErrorAt("", 0, violation);
    }

    static void Switch(Instance inst, bool on)
    {
        if (inst.Enabled == on) return;
        inst.Enabled = on;
        if (on) inst.WasEnabled = true;
        if (inst.Failed) return;
        if (on) Invoke(inst, static s => s.OnEnable());
        else Invoke(inst, static s => s.OnDisable());
    }

    /// <summary>A physics event for one script: 0 trigger enter, 1 trigger exit, 2 collision enter, 3 collision
    /// exit.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_physics_event")]
    public static void PhysicsEvent(ulong handle, ulong other, int kind)
    {
        if (!s_instances.TryGetValue(handle, out Instance? inst) || !inst.Enabled || inst.Failed) return;
        var o = new Entity(other);
        switch (kind)
        {
            case 0: Invoke(inst, static (s, e) => s.OnTriggerEnter(e), o); break;
            case 1: Invoke(inst, static (s, e) => s.OnTriggerExit(e), o); break;
            case 2: Invoke(inst, static (s, e) => s.OnCollisionEnter(e), o); break;
            default: Invoke(inst, static (s, e) => s.OnCollisionExit(e), o); break;
        }
    }

    /// <summary>An animator clip's event (M3-G step 18, D-190): OnAnimationEvent on a started script that is on.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_animation_event")]
    public static void AnimationEvent(ulong handle, byte* name, int length)
    {
        if (!s_instances.TryGetValue(handle, out Instance? inst) || !inst.Enabled || !inst.Started || inst.Failed) return;
        string n = name == null || length <= 0 ? "" : System.Text.Encoding.UTF8.GetString(name, length);
        Invoke(inst, static (s, x) => s.OnAnimationEvent(x), n);
    }

    /// <summary>After a scene load (M3-G step 6, D-178): OnSceneLoaded on a started script that is on.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_scene_loaded")]
    public static void SceneLoaded(ulong handle, byte* path, int length)
    {
        if (!s_instances.TryGetValue(handle, out Instance? inst) || !inst.Enabled || !inst.Started || inst.Failed) return;
        string p = path == null || length <= 0 ? "" : System.Text.Encoding.UTF8.GetString(path, length);
        Invoke(inst, static (s, p) => s.OnSceneLoaded(p), p);
    }

    static readonly Dictionary<(Type, string), MethodInfo?> s_methods = new();

    /// <summary>Calls a public method by name with the element that sent it (game UI events, D-108): one with no
    /// parameters, or one taking an Entity. 1 if the script has it.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_call")]
    public static int CallMethod(ulong handle, byte* methodUtf8, ulong sender)
    {
        try
        {
            if (!s_instances.TryGetValue(handle, out Instance? inst) || inst.Failed || !inst.Enabled) return 0;
            string name = Utf8(methodUtf8);
            Type type = inst.Script.GetType();
            if (!s_methods.TryGetValue((type, name), out MethodInfo? method))
            {
                method = null;
                foreach (MethodInfo m in type.GetMethods(BindingFlags.Instance | BindingFlags.Public))
                {
                    if (m.Name != name || m.ReturnType != typeof(void)) continue;
                    ParameterInfo[] p = m.GetParameters();
                    if (p.Length == 0 || (p.Length == 1 && p[0].ParameterType == typeof(Entity))) method = m;
                }
                s_methods[(type, name)] = method;
            }
            if (method == null) return 0;
            object[]? args = method.GetParameters().Length == 1 ? new object[] { new Entity(sender) } : null;
            Invoke(inst, static (s, call) =>
            {
                try { call.Method.Invoke(s, call.Args); }
                catch (TargetInvocationException ex) when (ex.InnerException != null)
                {
                    System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(ex.InnerException).Throw();
                }
            }, (Method: method, Args: args));
            return 1;
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return 0;
        }
    }

    /// <summary>The object is being destroyed, or the script removed: OnDisable, OnDestroy, and it's gone.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_destroy")]
    public static void Destroy(ulong handle)
    {
        if (!s_instances.TryGetValue(handle, out Instance? inst)) return;
        Switch(inst, false);
        if (inst.WasEnabled && !inst.Failed) Invoke(inst, static s => s.OnDestroy());
        s_instances.Remove(handle);
        Callbacks.ForgetOwner(handle); // its timers and event handlers go with it (the engine forgets them too)
    }

    /// <summary>A timer or event handler a script registered (Timers, Events; M3-G step 4), by the engine's id,
    /// with the event's value. `last`: the engine forgets it after this call. 1: it ran; 2: skipped (the script is
    /// paused); 0: the script doesn't have it (the code was reloaded since), so the engine drops it.</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_invoke")]
    public static int InvokeCallback(ulong handle, long id, int kind, double number, float x, float y, float z,
                                     ulong entity, byte* text, int textLength, int last)
    {
        try
        {
            if (!s_instances.TryGetValue(handle, out Instance? inst)) return 0;
            Delegate? fn = Callbacks.Find(id, handle);
            if (fn == null) return 0;
            if (last != 0) Callbacks.Forget(id);
            if (inst.Failed) return 2; // paused until the scripts are rebuilt: skipped
            string? str = kind == (int)Value.Kind.String
                ? Encoding.UTF8.GetString(text, Math.Max(0, textLength)) : null;
            Value value = Value.From(kind, number, new Vector3(x, y, z), entity, str);
            Invoke(inst, static (_, call) =>
            {
                if (call.Fn is Action<Value> withValue) withValue(call.Value);
                else if (call.Fn is Action plain) plain();
            }, (Fn: fn, Value: value));
            return 1;
        }
        catch (Exception ex)
        {
            Host.Report(ex);
            return 1;
        }
    }

    /// <summary>Every script goes (Stop).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_destroy_all")]
    public static void DestroyAll() => DestroyAllScripts();

    /// <summary>How many instances exist (tests).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_instance_count")]
    public static int InstanceCount() => s_instances.Count;

    static void DestroyAllScripts()
    {
        s_instances.Clear();
        Callbacks.Clear();
        s_gameThread?.Close(); // whatever was still waiting belongs to the game that's ending
        s_gameThread = null;
    }

    static void Unload()
    {
        s_classes.Clear();
        s_brokenClasses.Clear();
        s_game = null;
        if (s_context != null)
        {
            s_context.Unload(); // collected once nothing references the old code
            s_oldContexts.Add(new WeakReference(s_context));
        }
        s_context = null;
    }

    static GameContext LoadInto(string path, out Assembly game)
    {
        var context = new GameContext();
        using (var dll = File.OpenRead(path))
        {
            string pdb = Path.ChangeExtension(path, ".pdb");
            using var symbols = File.Exists(pdb) ? File.OpenRead(pdb) : null;
            game = context.LoadFromStream(dll, symbols); // from bytes: the file stays free for the next build
        }
        return context;
    }

    static void IndexClasses()
    {
        s_methods.Clear(); // the types are new
        // What Entity.GetScript and friends hand out (Ayana.Engine/Scripts.cs).
        ScriptObjects.Find = static handle => s_instances.TryGetValue(handle, out Instance? inst) ? inst.Script : null;
        // Whose timers and event handlers new ones are (Ayana.Engine/Callbacks.cs).
        Callbacks.CurrentScript = static () => (s_gameThread?.Owner as Instance)?.Handle ?? 0;
        s_classes.Clear();
        foreach (Type t in s_game!.GetTypes())
            if (t.IsClass && !t.IsAbstract && typeof(Behaviour).IsAssignableFrom(t))
                s_classes[t.Name] = t;
    }

    // --- Hot reload (M3 step 9, D-058) ---------------------------------------------------------------------------

    /// <summary>Swaps the game code while it runs: every instance's fields are kept by name (values of the same
    /// type; enums by name, else by value), the old code is unloaded, and the instances continue with the new code without
    /// OnStart. Static fields start over. Returns the new description, like LoadGame; null if the new code can't
    /// load (the old code keeps running).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_reload_game")]
    public static byte* ReloadGame(byte* pathUtf8)
    {
        try
        {
            // 1. Load the new code first: if it fails, nothing changes.
            GameContext context = LoadInto(Utf8(pathUtf8), out Assembly game);
            // 2. Capture the state.
            var saved = new List<(Instance Old, Dictionary<string, object?> Fields)>();
            foreach (Instance inst in s_instances.Values) saved.Add((inst, Capture(inst.Script)));
            // 3. Switch.
            s_instances.Clear();
            Callbacks.Clear(); // delegates into the old code: the engine drops their timers and handlers
            s_gameThread?.Close(); // old code mustn't continue
            s_gameThread = null;
            Unload();
            s_context = context;
            s_game = game;
            IndexClasses();
            // 4. Recreate every script, then restore: a field may refer to another script.
            int kept = 0, dropped = 0;
            var restored = new List<(Behaviour Script, Dictionary<string, object?> Fields)>();
            foreach (var (old, fields) in saved)
            {
                string name = old.Script.GetType().Name;
                if (!s_classes.TryGetValue(name, out Type? type))
                {
                    ++dropped;
                    Engine.Warn($"C#: '{name}' is gone from the scripts; '{SafeName(old.Entity)}' runs without it until Stop");
                    continue;
                }
                if (Construct(type, old.Entity) is not Behaviour script)
                {
                    ++dropped;
                    continue;
                }
                script.Attach(new Entity(old.Entity), old.Handle);
                s_instances.Add(old.Handle, new Instance
                {
                    Handle = old.Handle, Script = script, Entity = old.Entity, Started = old.Started,
                    Enabled = old.Enabled, WasEnabled = old.WasEnabled,
                });
                restored.Add((script, fields));
                ++kept;
            }
            foreach (var (script, fields) in restored) Restore(script, fields);
            return Text($"reloaded {kept} {dropped}\n" + Describe());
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

    // Fields of the script's own classes (not Behaviour's), whatever their visibility, auto-properties' included.
    static IEnumerable<FieldInfo> StateFields(Type type)
    {
        for (Type? t = type; t != null && t != typeof(Behaviour); t = t.BaseType)
            foreach (FieldInfo f in t.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic |
                                                BindingFlags.DeclaredOnly))
                // Not readonly. Of what the compiler generates, only the fields behind auto-properties
                // ({ get; set; }) are the script's state.
                if (!f.IsInitOnly && (!f.Name.Contains('<') || f.Name.EndsWith(">k__BackingField", StringComparison.Ordinal)))
                    yield return f;
    }

    // A field that refers to a script is carried as that script's handle, and points at its new object.
    readonly record struct ScriptReference(ulong Handle);

    static Dictionary<string, object?> Capture(Behaviour script)
    {
        var fields = new Dictionary<string, object?>();
        foreach (FieldInfo f in StateFields(script.GetType()))
        {
            object? value = f.GetValue(script);
            if (value is Behaviour other) fields[f.Name] = new ScriptReference(other.Handle);
            else if (Transferable(f.FieldType)) fields[f.Name] = value;
        }
        return fields;
    }

    // Values that mean the same after a reload: framework and engine types (their Type objects don't change),
    // and the game's enums (converted by value). References to the game's own classes can't be carried.
    static bool Transferable(Type t) =>
        t.IsEnum || t.Assembly == typeof(object).Assembly || t.Assembly == typeof(Vector3).Assembly ||
        t.Assembly == typeof(Behaviour).Assembly && !typeof(Behaviour).IsAssignableFrom(t);

    static void Restore(Behaviour script, Dictionary<string, object?> fields)
    {
        foreach (FieldInfo f in StateFields(script.GetType()))
        {
            if (!fields.TryGetValue(f.Name, out object? value)) continue; // a new field keeps its initializer
            try
            {
                if (value is ScriptReference reference)
                {
                    // Null if that script is gone, or no longer fits the field.
                    Behaviour? target = ScriptObjects.Find(reference.Handle);
                    f.SetValue(script, target != null && f.FieldType.IsInstanceOfType(target) ? target : null);
                }
                else if (value == null)
                {
                    if (!f.FieldType.IsValueType) f.SetValue(script, null);
                }
                else if (f.FieldType.IsEnum && value.GetType().IsEnum)
                {
                    // By name (reordered members keep their meaning), else by value.
                    string? name = Enum.GetName(value.GetType(), value);
                    f.SetValue(script, name != null && Enum.IsDefined(f.FieldType, name)
                                           ? Enum.Parse(f.FieldType, name)
                                           : Enum.ToObject(f.FieldType, Convert.ToInt64(value, CultureInfo.InvariantCulture)));
                }
                else if (f.FieldType == value.GetType())
                {
                    f.SetValue(script, value);
                }
                // else: the field's type changed: it keeps its initializer
            }
            catch (ArgumentException) { /* incompatible: keep the initializer */ }
        }
    }

    /// <summary>1 while a managed debugger (VS Code's coreclr, Visual Studio, Rider) is attached: Play's "Wait for
    /// debugger" holds OnStart until it is (D-064).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_debugger_attached")]
    public static int DebuggerAttached() => System.Diagnostics.Debugger.IsAttached ? 1 : 0;

    /// <summary>How many unloaded game-code contexts are still alive after a full collection (tests: 0 means the
    /// old code really went away).</summary>
    [UnmanagedCallersOnly(EntryPoint = "ayana_old_contexts_alive")]
    public static int OldContextsAlive()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        s_oldContexts.RemoveAll(w => !w.IsAlive);
        return s_oldContexts.Count;
    }

    // Runs a callback; an exception is reported where it happened and pauses that script.
    static void Invoke(Instance inst, Action<Behaviour> callback) =>
        Invoke(inst, static (s, run) => run(s), callback);

    // The argument is passed along rather than captured, so a frame's callbacks make no garbage.
    static void Invoke<TArgument>(Instance inst, Action<Behaviour, TArgument> callback, TArgument argument)
    {
        GameThread context = Context;
        SynchronizationContext? before = SynchronizationContext.Current;
        object? owner = context.Owner;
        SynchronizationContext.SetSynchronizationContext(context);
        context.Owner = inst;
        try { callback(inst.Script, argument); }
        catch (Exception ex)
        {
            inst.Failed = true;
            string cls = inst.Script.GetType().Name;
            ReportAt(ex, cls, $"in {cls} on '{SafeName(inst.Entity)}'; paused until the scripts are rebuilt");
        }
        finally
        {
            context.Owner = owner;
            SynchronizationContext.SetSynchronizationContext(before);
        }
    }

    static Exception Unwrap(Exception ex)
    {
        while (ex is TargetInvocationException or TypeInitializationException && ex.InnerException != null)
            ex = ex.InnerException;
        return ex;
    }

    // The first stack frame in the game's own code with a source line (from its .pdb). Engine calls throw from
    // inside Ayana.Engine, whose generated source is no place to send anyone.
    static (string File, int Line)? UserLine(Exception ex)
    {
        foreach (StackFrame frame in new StackTrace(ex, true).GetFrames())
        {
            string? file = frame.GetFileName();
            if (string.IsNullOrEmpty(file)) continue;
            string? assembly = DiagnosticMethodInfo.Create(frame)?.DeclaringAssemblyName;
            if (assembly != null && (assembly.StartsWith("Ayana.Engine", StringComparison.Ordinal) ||
                                     assembly.StartsWith("Ayana.Runtime", StringComparison.Ordinal)))
                continue;
            return (file, frame.GetFileLineNumber());
        }
        // An exception from a static constructor arrives with its stack only as text:
        // "   at Boom..cctor() in /path/Faults.cs:line 28".
        foreach (string text in (ex.StackTrace ?? "").Split('\n'))
        {
            if (text.Contains("at Ayana.", StringComparison.Ordinal)) continue;
            int start = text.IndexOf(") in ", StringComparison.Ordinal);
            int end = text.LastIndexOf(":line ", StringComparison.Ordinal);
            if (start >= 0 && end > start && int.TryParse(text[(end + 6)..].Trim(), out int line))
                return (text[(start + 5)..end], line);
        }
        return null;
    }

    static void ReportAt(Exception ex, string scriptClass, string where)
    {
        string what = $"{ex.GetType().Name}: {ex.Message} ({where})";
        try
        {
            (string File, int Line) at = UserLine(ex)
                ?? (s_brokenClasses.TryGetValue(scriptClass, out var broken) ? broken : (scriptClass + ".cs", 0));
            Engine.ErrorAt(at.File, at.Line, what);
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
