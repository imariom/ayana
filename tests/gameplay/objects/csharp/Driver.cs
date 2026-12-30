// Objects parity (tests/gameplay/objects): the same as Driver.lua and Driver.cpp.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x + 0.5);
    static string Where(Entity e) => $"({R(e.Position.X)},{R(e.Position.Y)})";
    static string ParentName(Entity e) => e.Parent is Entity p ? p.Name : "none";
    static string Bool(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Pool bullets = null!;
    Entity first, pooled;

    public override void OnStart()
    {
        Entity b = Scene.Instantiate("Prefabs/Bullet.prefab", new Vector3(1, 2, 0), 90)!.Value;
        Engine.Print($"parity: instantiated {b.Name} at {Where(b)} turned {R(b.Rotation)} trail {Bool(b.FindChild("Trail") != null)} parent {ParentName(b)} children {b.Children().Length} first {b.Children()[0].Name} its own {b.Children()[0].Children().Length}");
        Engine.Print($"parity: missing prefab fails {Bool(Fails(() => Scene.Instantiate("Prefabs/Missing.prefab")))}");
        Engine.Print($"parity: a scene isn't a prefab {Bool(Fails(() => Scene.Instantiate("Scenes/Main.scene")))}");
        Entity holder = Scene.Find("Holder")!.Value;
        Entity c = Scene.Instantiate("Prefabs/Bullet.prefab", null, null, holder)!.Value;
        Engine.Print($"parity: {c.Name} under {ParentName(c)} at {Where(c)}");
        c.SetParent();
        Engine.Print($"parity: {c.Name} moved to {ParentName(c)} at {Where(c)}");
        holder.SetParent(c);
        bool cycle = Fails(() => c.SetParent(holder));
        bool itself = Fails(() => c.SetParent(c));
        Engine.Print($"parity: holder under {ParentName(holder)}, cycle fails {Bool(cycle)}, itself fails {Bool(itself)}");
        Engine.Print($"parity: sprites {Scene.FindWith("SpriteRenderer").Length}, unknown fails {Bool(Fails(() => Scene.FindWith("Nope")))}");
        Engine.Print($"parity: negative delay fails {Bool(Fails(() => b.Destroy(-1)))}");
        b.Destroy(0.25f);
        first = b;
        bullets = new Pool("Prefabs/Bullet.prefab");
    }

    public override void OnUpdate(float dt)
    {
        long f = Game.Frame();
        if (f == 1)
        {
            pooled = bullets.Get(new Vector3(5, 0, 0))!.Value;
            Engine.Print($"parity: pool made {pooled.Name} at {Where(pooled)}, available {bullets.Available}");
        }
        else if (f == 2)
        {
            bullets.Release(pooled);
            bullets.Release(pooled);
            Engine.Print($"parity: released, active {Bool(pooled.Active)}, available {bullets.Available}");
        }
        else if (f == 4)
        {
            Entity again = bullets.Get(new Vector3(6, 0, 0))!.Value;
            Engine.Print($"parity: pool gave back the same {Bool(again == pooled)} at {Where(again)}, active {Bool(again.Active)}, available {bullets.Available}");
        }
        else if (f == 5)
        {
            var sparks = new Pool(Scene.Find("Spark")!.Value);
            Entity s = sparks.Get(new Vector3(0, 7, 0))!.Value;
            Engine.Print($"parity: spark copy {s.Name} active {Bool(s.Active)} at {Where(s)}");
        }
        else if (f == 20)
        {
            Engine.Print($"parity: first bullet exists {Bool(first.Exists)}");
            pooled.Destroy();
        }
        else if (f == 21)
        {
            Engine.Print($"parity: pooled exists {Bool(pooled.Exists)}, available {bullets.Available}");
            bullets.Release(pooled);
            Entity n = bullets.Get()!.Value;
            Engine.Print($"parity: pool made a new one {Bool(n != pooled)} at {Where(n)}");
        }
        else if (f == 25)
        {
            Game.Quit();
        }
    }
}
