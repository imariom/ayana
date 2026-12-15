// Objects reused instead of made and destroyed (M3-G step 7, D-179): bullets, coins, effects. The same as Lua's
// pool.new (ScriptSystem.cpp) and C++'s Pool (Module.h).
//
//     readonly Pool bullets = new("Prefabs/Bullet.prefab");
//     Entity? b = bullets.Get(Position);   // a released bullet switched back on, else a new one
//     bullets.Release(b.Value);            // switched off, kept for the next Get

using System.Collections.Generic;
using System.Numerics;

namespace Ayana;

/// <summary>Objects reused instead of made and destroyed: copies of a prefab or of a template object. A released
/// object is switched off; Get switches it back on (its scripts' OnEnable runs again at the next frame, not
/// OnStart).</summary>
public sealed class Pool
{
    readonly string? _prefab;
    readonly Entity _template;
    readonly List<Entity> _free = new();

    /// <summary>A pool of copies of a prefab asset ("Prefabs/Bullet.prefab").</summary>
    public Pool(string prefabPath) => _prefab = prefabPath;

    /// <summary>A pool of copies of a template object (often kept inactive).</summary>
    public Pool(Entity template) => _template = template;

    /// <summary>A released object switched back on (moved to `at`), else a new one.</summary>
    public Entity? Get(Vector3? at = null)
    {
        while (_free.Count > 0)
        {
            Entity e = _free[^1];
            _free.RemoveAt(_free.Count - 1);
            if (!e.Exists) continue; // destroyed meanwhile (a scene load)
            if (at is Vector3 p) e.Position = p;
            e.Active = true;
            return e;
        }
        return _prefab != null ? Scene.Instantiate(_prefab, at) : Scene.Spawn(_template, at);
    }

    /// <summary>Switches the object off and keeps it for the next Get.</summary>
    public void Release(Entity e)
    {
        if (!e.Exists || _free.Contains(e)) return;
        e.Active = false;
        _free.Add(e);
    }

    /// <summary>How many released objects wait for Get.</summary>
    public int Available
    {
        get
        {
            int n = 0;
            foreach (Entity e in _free)
                if (e.Exists) n++;
            return n;
        }
    }
}
