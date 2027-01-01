// Garden.cs: the round. Who plays, where the berries are, who brought home how many, both cameras and the words on
// the screen. The same as Garden.lua and Garden.cpp.
using Ayana;
using System;
using System.Numerics;

public class Garden : Behaviour
{
    const int Full = 5; // berries one can carry
    const double Round = 60, Grows = 8, Golden = 12; // seconds of a round, until a berry is back, between golden ones
    static readonly string[] Names = { "One", "Two" };
    static readonly string[] Colors = { "Coral", "Teal" };

    class Bush { public Entity Berry; public double Back; } // when it's ripe again
    class Loose { public Entity Berry; public Vector3 Speed; public double Ready, Gone; } // thrown out of someone's hands

    readonly Entity[] pips = new Entity[2], baskets = new Entity[2], cameras = new Entity[2];
    readonly Bush[] bushes = new Bush[9];
    readonly Loose[] loose = new Loose[10];
    Entity golden;
    readonly int[] home = new int[2];
    double goldenAt, left, rest;
    int shown;

    static int Players => GameState.Two ? 2 : 1;
    static Entity Find(string name) => Scene.Find(name)!.Value;
    static float Flat(Vector3 a, Vector3 b) => MathF.Sqrt((a.X - b.X) * (a.X - b.X) + (a.Z - b.Z) * (a.Z - b.Z)); // seen from above

    void ShowScores()
    {
        UI.SetText("Solo Score", home[0].ToString());
        UI.SetText("Score One", home[0].ToString());
        UI.SetText("Score Two", home[1].ToString());
        bool round = UI.Find("Lobby") is Entity lobby && !lobby.Active;
        UI.Show("Time", round);
        UI.Show("Solo Score", round && !GameState.Two);
        UI.Show("Score One", round && GameState.Two);
        UI.Show("Score Two", round && GameState.Two);
    }

    // The second player is there from now on: each has half of the screen, and plays with devices of their own.
    void Join(string first, string second)
    {
        Input.SetDevices(1, first);
        Input.SetDevices(2, second);
        GameState.Two = true;
        pips[1].Active = true;
        cameras[1].Active = true;
        if (cameras[0].CameraComponent is CameraComponent camera) camera.ScreenSize = new Vector2(0.5f, 1);
        UI.Show("Divider");
        UI.SetText("Join", second == "keyboard_right" ? "Coral: WASD, Space, Left Shift.  Teal: arrows, Enter, Right Shift" : "Coral: WASD, Space, Shift.  Teal: stick, A, X");
        ShowScores();
        Audio.Play("Sounds/home.wav", 0.6f);
        Engine.Print($"game: a second player joins with {second} at frame {Game.Frame()}");
    }

    bool SomeoneJoins()
    {
        if (GameState.Two) return false;
        string device = Input.LastDevice();
        if (Input.Pressed("enter")) Join("keyboard_left", "keyboard_right");
        else if (device.StartsWith("pad") && Input.Pressed("pad_start")) Join("keyboard", device);
        else return false;
        return true;
    }

    void Begin()
    {
        GameState.Playing = true;
        for (int who = 0; who < 2; ++who)
        {
            GameState.Carried[who] = home[who] = 0;
            for (int i = 1; i <= 12; ++i) Find($"Basket {Names[who]} {i}").Active = false;
        }
        (left, shown, goldenAt) = (Round, 0, Golden);
        golden.Active = false;
        foreach (Bush b in bushes)
        {
            b.Berry.Active = true;
            b.Back = 0;
        }
        foreach (Loose l in loose) l.Berry.Active = false;
        UI.Show("Lobby", false);
        ShowScores();
        Events.Emit("begin");
        Engine.Print($"game: a round for {Players} begins at frame {Game.Frame()}");
    }

    void Finish()
    {
        GameState.Playing = false;
        GameState.Winner = !GameState.Two || home[0] > home[1] ? 0 : home[1] > home[0] ? 1 : -1;
        rest = 1.5;
        string title = $"{home[0]} berries brought home";
        if (GameState.Two)
            title = GameState.Winner < 0 ? $"{home[0]} each: a draw" : $"{Colors[GameState.Winner]} wins, {Math.Max(home[0], home[1])} to {Math.Min(home[0], home[1])}";
        UI.SetText("Title", title);
        UI.SetText("Begin", "Jump to play again");
        UI.Show("Lobby");
        ShowScores();
        Audio.Play("Sounds/end.wav", 0.7f);
        Engine.Print($"game: {title} at frame {Game.Frame()}");
    }

    // What someone carried flies apart in a ring. Into the sea, it's gone.
    void Scatter(int who)
    {
        int count = GameState.Carried[who];
        GameState.Carried[who] = 0;
        foreach (Loose l in loose)
        {
            if (count == 0) break;
            if (l.Berry.Active) continue;
            float a = count * 2.4f + who + 1;
            l.Berry.Position = pips[who].Position + new Vector3(0, 1.3f, 0);
            l.Berry.Active = true;
            l.Speed = new Vector3(MathF.Sin(a) * 3.2f, 5, MathF.Cos(a) * 3.2f);
            (l.Ready, l.Gone) = (Game.Time() + 0.6, Game.Time() + 7);
            count -= 1;
        }
    }

    static void Take(int who, int count)
    {
        GameState.Carried[who] = Math.Min(Full, GameState.Carried[who] + count);
        Audio.Play("Sounds/pick.wav", 0.5f, 0.9f + 0.1f * GameState.Carried[who]);
    }

    void Pick(int who)
    {
        Vector3 at = pips[who].Position;
        double now = Game.Time();
        foreach (Bush b in bushes)
        {
            if (!b.Berry.Active || GameState.Carried[who] >= Full || Flat(at, b.Berry.Position) >= 1.05f) continue;
            b.Berry.Active = false;
            b.Back = now + Grows;
            Take(who, 1);
        }
        foreach (Loose l in loose)
        {
            if (!l.Berry.Active || now <= l.Ready || GameState.Carried[who] >= Full || Vector3.Distance(at + new Vector3(0, 0.3f, 0), l.Berry.Position) >= 0.9f) continue;
            l.Berry.Active = false;
            Take(who, 1);
        }
        if (golden.Active && Flat(at, golden.Position) < 0.9f) // as many as one can carry, at once
        {
            golden.Active = false;
            Take(who, Full);
            Engine.Print($"game: {Colors[who]} has the golden berry at frame {Game.Frame()}");
        }
    }

    void BringHome(int who)
    {
        int count = GameState.Carried[who];
        if (count == 0 || Flat(pips[who].Position, baskets[who].Position) > 1.6f) return;
        for (int i = home[who] + 1; i <= Math.Min(12, home[who] + count); ++i) Find($"Basket {Names[who]} {i}").Active = true;
        home[who] += count;
        GameState.Carried[who] = 0;
        ShowScores();
        Audio.Play("Sounds/home.wav", 0.7f);
        Events.Emit("home", who);
        Engine.Print($"game: {Colors[who]} brings {count} home at frame {Game.Frame()}: {home[who]}");
    }

    public override void OnStart()
    {
        (GameState.Playing, GameState.Two, GameState.Winner) = (false, false, -1);
        for (int i = 0; i < 2; ++i)
        {
            (GameState.Carried[i], GameState.Bumping[i]) = (0, false);
            (pips[i], baskets[i], cameras[i]) = (Find($"Pip {Names[i]}"), Find($"Basket {Names[i]}"), Find($"Camera {Names[i]}"));
        }
        for (int i = 0; i < bushes.Length; ++i) bushes[i] = new Bush { Berry = Find($"Berry {i + 1}") };
        for (int i = 0; i < loose.Length; ++i) loose[i] = new Loose { Berry = Find($"Loose Berry {i + 1}") };
        golden = Find("Golden Berry");
    }

    public override void OnUpdate(float dt)
    {
        bool joined = SomeoneJoins();
        if (!GameState.Playing)
        {
            rest -= dt;
            if (rest <= 0 && !joined && Input.ActionPressed("jump")) Begin();
            return;
        }

        left -= dt;
        if ((int)Math.Ceiling(left) != shown)
        {
            shown = (int)Math.Ceiling(left);
            UI.SetText("Time Text", shown.ToString());
        }
        if (left <= 0)
        {
            Finish();
            return;
        }

        double now = Game.Time();
        foreach (Bush b in bushes)
        {
            if (b.Berry.Active || now <= b.Back) continue;
            b.Berry.Active = true;
            b.Berry.Scale = new Vector3(0.05f);
            Tween.To(b.Berry, "Transform.scale", new Vector3(0.42f, 0.395f, 0.42f), 0.5, ease: "back");
        }
        if (!golden.Active && Round - left > goldenAt)
        {
            golden.Active = true;
            goldenAt += Golden;
        }
        golden.Position = new Vector3(0, 2 + 0.15f * (float)Math.Sin(now * 3), 0);
        foreach (Loose l in loose)
        {
            if (l.Berry.Active) Fly(l, dt, now);
        }

        for (int who = 0; who < Players; ++who)
        {
            Pick(who);
            BringHome(who);
            if (pips[who].Position.Y < -1.3f)
            {
                GameState.Carried[who] = 0;
                Audio.Play("Sounds/splash.wav", 0.6f);
                Events.Emit("fell", who);
                Engine.Print($"game: {Colors[who]} falls in the sea at frame {Game.Frame()}");
            }
            int other = 1 - who;
            if (GameState.Two && GameState.Bumping[who] && Vector3.Distance(pips[0].Position, pips[1].Position) < 1.15f)
            {
                GameState.Bumping[who] = false;
                Engine.Print($"game: {Colors[who]} bumps {Colors[other]}, who had {GameState.Carried[other]}, at frame {Game.Frame()}");
                Scatter(other);
                Audio.Play("Sounds/bump.wav", 0.8f);
                Events.Emit("bumped", other);
            }
        }
    }

    void Fly(Loose l, float dt, double now)
    {
        Vector3 from = l.Berry.Position, to = from + l.Speed * dt;
        l.Speed.Y -= 18 * dt;
        if (Physics.Raycast(from, to - new Vector3(0, 0.18f, 0), pips[0]) is RaycastHit hit)
        {
            to = hit.Point + new Vector3(0, 0.18f, 0);
            l.Speed = new Vector3(l.Speed.X * 0.4f, MathF.Max(0, -l.Speed.Y * 0.4f - 0.8f), l.Speed.Z * 0.4f);
        }
        l.Berry.Position = to;
        if (now > l.Gone || to.Y < -1.2f) l.Berry.Active = false;
    }

    public override void OnLateUpdate(float dt)
    {
        for (int who = 0; who < Players; ++who)
        {
            Vector3 away = GameState.Two ? new Vector3(0, 7.8f, 8.8f) : new Vector3(0, 7.2f, 8.5f);
            Vector3 from = cameras[who].Position, to = pips[who].Position + away;
            cameras[who].Position = from + (to - from) * MathF.Min(1, dt * 5);
        }
    }
}
