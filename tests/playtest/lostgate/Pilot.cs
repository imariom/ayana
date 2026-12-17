using Ayana;
using System;
using System.Collections.Generic;
using System.Numerics;

/// <summary>Plays the Lost Gate sample from start to end, for test_lostgate.py, which adds it to a copy of the game. It only tells the
/// explorer where to walk and when to jump: the rest is the game's own physics, stones, shards and gate.</summary>
public class Pilot : Behaviour
{
    readonly List<(string Name, Action Begin, Func<bool> Done)> plan = new();
    Explorer explorer = null!;
    LostGate game = null!;
    int at = -1;
    float since;

    Vector3 Me => explorer.Position;
    static Vector3 Place(string name) => Scene.Find(name)!.Value.Position;

    void Walk(float x, float z, bool run = true) => plan.Add(($"walk to {x}, {z}", () => explorer.WalkTo(new Vector3(x, 0, z), run), () => !explorer.Walking));
    void Until(string name, Func<bool> done) => plan.Add((name, () => { }, done));
    void Do(string name, Action act) => plan.Add((name, act, () => true));

    public override void OnStart()
    {
        explorer = Scene.FindTag("Player")!.Value.GetScript<Explorer>()!;
        game = LostGate.Find();
        Vector3 ferry = Place("Stone Ferry"), lift = Place("Stone Lift");
        bool Near(string stone, Vector3 home) => (Place(stone) - home).Length() < 0.02f;
        bool Away(string stone, Vector3 home) => !Near(stone, home);

        Until("the game has started", () => game.Started);
        Walk(0, 1);
        Until("shard 1", () => game.Shards == 1);
        // Over the water on the floating stone: wait for it, jump on, ride there and back, jump off.
        Walk(0.2f, 5);
        Walk(4.0f, ferry.Z);
        Until("the ferry is away", () => Away("Stone Ferry", ferry));
        Until("the ferry is here", () => Near("Stone Ferry", ferry));
        Do("jump on", explorer.Jump);
        Walk(ferry.X, ferry.Z);
        Until("shard 2", () => game.Shards == 2);
        Until("the ferry is back", () => Near("Stone Ferry", ferry));
        Do("jump off", explorer.Jump);
        Walk(3.8f, ferry.Z);
        // The side path.
        Walk(0.2f, 5);
        Walk(0.2f, -4);
        Walk(-1.5f, -9);
        Walk(-4.5f, -15);
        Until("shard 3", () => game.Shards == 3);
        // Over the bridge.
        Walk(-1.5f, -9);
        Walk(0.8f, -5.2f);
        Walk(8.04f, -5.3f);
        Until("shard 4", () => game.Shards == 4);
        Walk(12.4f, -5.3f);
        Walk(15.0f, -6.6f);
        // Up on the lift.
        Walk(lift.X - 2.2f, lift.Z);
        Until("the lift is away", () => Away("Stone Lift", lift));
        Until("the lift is down", () => Near("Stone Lift", lift));
        Walk(lift.X, lift.Z);
        Until("shard 5", () => game.Shards == 5);
        Until("the lift is down again", () => Near("Stone Lift", lift));
        Walk(lift.X - 2.4f, lift.Z);
        // Up to the ruins.
        Walk(13.2f, -10);
        Walk(12.5f, -14);
        Walk(11, -18);
        Walk(10.4f, -20);
        Walk(10.4f, -23);
        Walk(10.5f, -25.6f);
        Until("the end", () => game.Won);
    }

    public override void OnUpdate(float dt)
    {
        if (at >= plan.Count) return;
        since += dt;
        if (at < 0 || plan[at].Done())
        {
            if (at >= 0) Engine.Print($"pilot: {plan[at].Name} ({since:0.0} s) at {Me.X:0.0} {Me.Y:0.0} {Me.Z:0.0}");
            since = 0f;
            if (++at < plan.Count) plan[at].Begin();
            else Engine.Print($"pilot: done after {Game.Time():0} s");
        }
        else if (since > 25f)
        {
            Engine.Print($"pilot: STUCK at '{plan[at].Name}', {Me.X:0.0} {Me.Y:0.0} {Me.Z:0.0}");
            Game.Quit();
        }
    }
}
