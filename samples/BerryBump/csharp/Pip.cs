// Pip.cs: one of the two creatures. It runs, jumps and bumps, and its face and body show how it's doing, with the
// morph targets of its model. The same as Pip.lua and Pip.cpp.
using Ayana;
using System;
using System.Numerics;

public class Pip : Behaviour
{
    const float Speed = 6.5f, Jump = 8.6f, Dash = 12;

    int who;
    Entity look;
    Vector3 start, push;
    readonly Entity[] berries = new Entity[5];
    float facing, phase, alive;
    float dash, dashAgain, dizzy; // seconds left
    float glad, still; // seconds left of joy, seconds since it last moved
    float squash, squashing; // how flat it is, and how fast that changes: a spring
    float smile, open, falling;
    bool grounded = true;

    static float Degrees(Vector3 to) => MathF.Atan2(to.X, to.Z) * 180 / MathF.PI;

    void BackToStart()
    {
        (Entity.Position, Entity.Velocity) = (start, Vector3.Zero);
        dash = dashAgain = dizzy = facing = 0;
    }

    public override void OnStart()
    {
        who = Entity.Name == "Pip Two" ? 1 : 0;
        look = Entity.FindChild($"{Entity.Name} Look")!.Value;
        start = Entity.Position;
        for (int i = 0; i < berries.Length; ++i) berries[i] = Entity.FindChild($"{Entity.Name} Berry {i + 1}")!.Value;
        alive = (who + 1) * 0.9f; // they don't blink at the same time
        Events.On("begin", BackToStart);
        Events.On("home", whose => { if ((int)whose.AsNumber == who) glad = 1.2f; });
        Events.On("fell", whose =>
        {
            if ((int)whose.AsNumber != who) return;
            BackToStart();
            dizzy = 0.6f;
        });
        Events.On("bumped", whose =>
        {
            if ((int)whose.AsNumber != who) return;
            Entity other = Scene.Find(who == 0 ? "Pip Two" : "Pip One")!.Value;
            Vector3 away = Entity.Position - other.Position;
            push = Vector3.Normalize(new Vector3(away.X, 0, away.Z + 0.001f)) * 7;
            Entity.Velocity = push + new Vector3(0, 5, 0);
            dizzy = 0.7f;
            squashing -= 6;
            Input.Rumble(0.5f, 0.8f, 0.25f);
        });
    }

    void Go(float dt)
    {
        Vector2 move = GameState.Playing && dizzy <= 0 ? Input.ActionVector("move", who + 1) : Vector2.Zero;
        float speed = Speed - 0.4f * GameState.Carried[who]; // berries are heavy
        Vector3 now = Entity.Velocity;
        Vector3 want = new Vector3(move.X * speed, 0, -move.Y * speed);
        if (dizzy > 0) want = push;
        push *= MathF.Max(0, 1 - 4 * dt);
        float up = now.Y;
        still = move.Length() > 0.1f || dash > 0 ? 0 : still + dt;
        if (dizzy <= 0 && dash <= 0 && (still == 0 || still > 1)) // where it goes, and after a while to whoever plays
        {
            float to = still == 0 ? Degrees(want) : 0;
            float turn = (to - facing + 540) % 360 - 180;
            facing += turn * MathF.Min(1, dt * (still == 0 ? 14 : 5));
        }
        if (GameState.Playing && dizzy <= 0)
        {
            if (grounded && Input.ActionPressed("jump", who + 1))
            {
                up = Jump;
                squashing -= 7;
                Audio.Play("Sounds/jump.wav", 0.4f);
            }
            if (dashAgain <= 0 && Input.ActionPressed("bump", who + 1))
            {
                (dash, dashAgain) = (0.22f, 0.9f);
                GameState.Bumping[who] = true;
                if (want.Length() > 0.5f) facing = Degrees(want);
                squashing += 5;
            }
        }
        if (dashAgain < 0.5f) GameState.Bumping[who] = false; // until Garden finds it has hit, or this
        if (dash > 0)
        {
            float a = facing * MathF.PI / 180;
            want = new Vector3(MathF.Sin(a) * Dash, 0, MathF.Cos(a) * Dash);
        }
        float k = MathF.Min(1, dt * (dash > 0 ? 40 : 12));
        Entity.Velocity = new Vector3(now.X + (want.X - now.X) * k, up, now.Z + (want.Z - now.Z) * k);
    }

    // The shapes of its model: 0 is as it was made, 1 is that shape in full.
    void Show(float dt)
    {
        Vector3 now = Entity.Velocity;
        float pace = MathF.Sqrt(now.X * now.X + now.Z * now.Z);
        bool onGround = Entity.CharacterController3D is CharacterController3D body && body.OnGround;
        if (onGround && !grounded && falling < -3) squashing += MathF.Min(9, -falling); // it lands
        (grounded, falling) = (onGround, now.Y);
        if (grounded && !GameState.Playing && GameState.Winner == who && GameState.Two) Entity.Velocity = new Vector3(0, 5, 0); // it has won: little jumps

        phase += dt * pace * 2.6f;
        float rest = grounded ? 0.16f * MathF.Sin(phase) * MathF.Min(1, pace / 3) + 0.03f * MathF.Sin(alive * 2.5f) : -0.25f;
        squashing += ((rest - squash) * 220 - squashing * 14) * dt;
        squash = Math.Clamp(squash + squashing * dt, -1, 1);
        look.SetMorph("Squash", MathF.Max(0, squash));
        look.SetMorph("Stretch", MathF.Max(0, -squash));

        glad -= dt;
        bool happy = glad > 0 || GameState.Carried[who] > 0 || (!GameState.Playing && GameState.Winner != 1 - who);
        bool wide = dizzy > 0 || !grounded || dash > 0;
        smile += ((happy && !wide ? 1 : 0) - smile) * MathF.Min(1, dt * 10);
        open += ((wide ? 1 : 0) - open) * MathF.Min(1, dt * 16);
        look.SetMorph("Smile", smile);
        look.SetMorph("Open", open);
        alive += dt;
        look.SetMorph("Blink", dizzy > 0 ? 0.6f : MathF.Max(0, 1 - MathF.Abs(alive % 2.9f - 0.1f) * 12));

        look.Rotation3d = new Vector3(0, facing + (dizzy > 0 ? dizzy * 900 : 0), 0);
        float top = 1 - 0.42f * MathF.Max(0, squash) + 0.32f * MathF.Max(0, -squash);
        float a = facing * MathF.PI / 180;
        for (int i = 1; i <= berries.Length; ++i)
        {
            berries[i - 1].Active = i <= GameState.Carried[who];
            float lean = 0.03f * i * i * MathF.Min(1, pace / Speed); // the pile leans back as it runs
            berries[i - 1].LocalPosition = new Vector3(-MathF.Sin(a) * lean, 1.48f * top + 0.27f * (i - 1), -MathF.Cos(a) * lean);
        }
    }

    public override void OnUpdate(float dt)
    {
        if (dt == 0) return;
        (dash, dashAgain, dizzy) = (dash - dt, dashAgain - dt, dizzy - dt);
        Go(dt);
        Show(dt);
    }
}
