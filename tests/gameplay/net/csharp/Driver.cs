// Multiplayer parity (tests/gameplay/net): the same as Driver.lua and Driver.cpp, at the server and at the player who joins.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    Entity? hero;
    bool seen, answered, looked, done;

    static void Say(string text) => Engine.Print("parity: " + text);
    static string B(bool b) => b ? "true" : "false";
    static string Fails(Action a)
    {
        try { a(); return "false"; }
        catch (Exception) { return "true"; }
    }

    public override void OnStart()
    {
        Say($"host {B(Net.IsHost())}, online {B(Net.Online())}");
        Events.On("net_ready", v =>
        {
            int me = (int)v.AsNumber;
            Say($"ready, it's me {B(me == Net.Player())}, players {Net.PlayerCount()}, called '{Net.PlayerName(me)}'");
        });
        Events.On("net_player_joined", v =>
        {
            if (!Net.IsHost()) return;
            int p = (int)v.AsNumber;
            Say($"joined: {Net.PlayerName(p)}, the last is them {B(Net.PlayerAt(Net.PlayerCount()) == p)}");
            Entity h = Scene.Instantiate("Prefabs/Hero.prefab", new Vector3(1, 2, 0))!.Value;
            hero = h;
            Net.SetOwner(h, p);
            Net.Set(h, "health", 100);
            Net.Set(h, "name", "Ann's");
            Net.Set(h, "alive", true);
            Net.Set(h, "home", new Vector3(4, 5, 6));
            Net.Set(h, "gone", 1);
            Net.Set(h, "gone", Value.Nil);
        });
        Events.On("net_player_left", v =>
        {
            if (!Net.IsHost()) return;
            Say($"left, still here {B(Net.PlayerName((int)v.AsNumber) != "")}, their hero {B(hero!.Value.Exists)}");
            hero = null;
            Game.Quit();
        });
        Events.On("net:ask", v =>
        {
            int from = Net.Sender();
            Say($"asked for {v.AsString} by the hero's owner {B(from == Net.Owner(hero!.Value))}");
            Net.SendTo(from, "answer", 42);
            Net.Set(hero.Value, "health", 70);
            Net.SendAll("look", hero.Value);
        });
        Events.On("net:answer", v =>
        {
            Say($"answer {v.AsNumber} from {Net.Sender()}");
            answered = true;
        });
        Events.On("net:look", v =>
        {
            Entity e = v.AsEntity!.Value;
            Say($"look at {Net.Get(e, "name").AsString} {e.Name}");
            looked = true;
        });
    }

    public override void OnFixedUpdate(float dt)
    {
        if (Net.IsHost() && hero is Entity h && Net.Get(h, "turned").IsNil && Net.Input(h, "turn", Vector3.Zero).AsVector.Y == 1)
        {
            Say("they turn");
            Net.Set(h, "turned", true);
        }
    }

    public override void OnUpdate(float dt)
    {
        if (Net.IsHost() || !Net.Online() || done) return;
        if (!seen)
        {
            hero = Scene.Find("Hero");
            if (hero is not Entity h) return;
            seen = true;
            Vector3 home = Net.Get(h, "home").AsVector;
            Say($"hero of mine {B(Net.Mine(h))}, {Net.Get(h, "name").AsString}, health {Net.Get(h, "health").AsNumber}, alive {B(Net.Get(h, "alive").AsBool)}, home {home.X}{home.Y}{home.Z}, gone {Net.Get(h, "gone", "yes").AsString}");
            Net.Set(h, "health", 1); // the host's to say
            Say($"health is still {Net.Get(h, "health").AsNumber}");
            Net.SetInput("turn", new Vector3(0, 1, 0));
            Net.Send("ask", "color");
        }
        else if (answered && looked && hero is Entity h && Net.Get(h, "turned").AsBool && Net.Get(h, "health").AsNumber == 70)
        {
            done = true;
            Say($"only the host makes objects {Fails(() => Scene.Instantiate("Prefabs/Hero.prefab"))}, loads scenes {Fails(() => Scene.Load("Scenes/Main.scene"))}, tells everyone {Fails(() => Net.SendAll("x"))}");
            Net.Leave();
            Say($"online {B(Net.Online())}, host {B(Net.IsHost())}, players {Net.PlayerCount()}");
            Game.Quit();
        }
    }
}
