using Ayana;
using System;
using System.Numerics;

/// <summary>A spectral wolf: it wanders near its den, chases the hero, winds up and lunges. Two sword hits
/// scatter it. wolf.png: walk x4, lunge, idle.</summary>
public class WolfAI : Behaviour
{
    public float ChaseSpeed = 2.7f;
    public float SightRange = 5.5f;
    public int Health = 2;

    enum State { Wander, Chase, WindUp, Lunge, Recover, Hurt, Dying }

    State state = State.Wander;
    Vector3 den;
    Vector2 heading;
    float timer;
    Entity healthBar = Entity.None;
    GameManager game = null!;
    PlayerController player = null!;

    /// <summary>Still standing: not being scattered.</summary>
    public bool Alive => state != State.Dying;

    public override void OnStart()
    {
        game = World.Game();
        player = World.Player();
        den = Position;
        healthBar = Entity.FindChild("Wolf Health " + Name[Name.LastIndexOf(' ')..].Trim()) ?? Entity.None;
        timer = (float)game.Random.NextDouble() * 2f;
    }

    public void Calm()
    {
        if (state == State.Dying) return;
        Position = den;
        state = State.Wander;
        timer = 2f;
    }

    public void Hit(Vector2 direction)
    {
        if (state == State.Dying) return;
        Health--;
        heading = direction;
        Audio.Play("Audio/hit.wav", 0.8f);
        World.Burst("Hit Sparks", Position + new Vector3(-direction.X * 0.35f, -direction.Y * 0.35f - 0.15f, 0), 18);
        state = Health > 0 ? State.Hurt : State.Dying;
        timer = Health > 0 ? 0.22f : 0.35f;
        if (state == State.Dying)
        {
            World.Burst("Wolf Burst", Position + new Vector3(0, -0.2f, 0), 48);
        }
    }

    /// <summary>The bar over a wolf that is fighting.</summary>
    void ShowHealth()
    {
        if (healthBar.IsNone) return;
        bool show = state != State.Dying && (state != State.Wander || Health < 2);
        healthBar.Active = show;
        // The bar is game UI in the world (D-126): its progress bar shows what's left.
        if (show && healthBar.FindChild("Wolf Health Track " + Name[Name.LastIndexOf(' ')..].Trim())?.UiProgressBar is UiProgressBar bar)
            bar.Value = Math.Clamp(Health, 0, 2);
    }

    public override void OnUpdate(float dt)
    {
        if (!game.Playing) // the title screen or the pause menu
        {
            Entity.Velocity = Vector3.Zero;
            return;
        }
        timer -= dt;
        var toPlayer = Vector2.Zero;
        float distance = float.MaxValue;
        if (!game.Won)
        {
            toPlayer = new Vector2(player.Position.X - Position.X, player.Position.Y - Position.Y);
            distance = toPlayer.Length();
            if (distance > 0.001f) toPlayer /= distance;
        }
        Vector2 velocity = Vector2.Zero;
        var tint = Vector4.One;
        int frame = -1; // -1: walk

        switch (state)
        {
            case State.Wander:
                if (timer <= 0f)
                {
                    timer = 1f + (float)game.Random.NextDouble() * 2f;
                    var home = new Vector2(den.X - Position.X, den.Y - Position.Y);
                    float angle = (float)game.Random.NextDouble() * MathF.Tau;
                    heading = game.Random.Next(3) == 0 ? Vector2.Zero
                        : home.Length() > 2.5f ? Vector2.Normalize(home) : new Vector2(MathF.Cos(angle), MathF.Sin(angle));
                }
                velocity = heading * 0.8f;
                if (heading == Vector2.Zero) frame = 5;
                if (distance < SightRange)
                {
                    state = State.Chase;
                    Audio.Play("Audio/howl.wav", 0.35f, 0.9f + (float)game.Random.NextDouble() * 0.2f);
                }
                break;
            case State.Chase:
                velocity = toPlayer * ChaseSpeed;
                if (distance > SightRange * 1.7f) { state = State.Wander; timer = 0f; }
                else if (distance < 1.6f) { state = State.WindUp; timer = 0.42f; }
                break;
            case State.WindUp: // a short warning: it crouches and flashes red
                frame = 5;
                tint = (int)(timer * 16f) % 2 == 0 ? new Vector4(1f, 0.42f, 0.34f, 1f) : new Vector4(1f, 0.74f, 0.66f, 1f);
                if (timer <= 0f) { state = State.Lunge; timer = 0.24f; heading = toPlayer; }
                break;
            case State.Lunge:
                velocity = heading * 7f;
                frame = 4;
                if (distance < 0.85f) player.Hurt(toPlayer);
                if (timer <= 0f) { state = State.Recover; timer = 0.7f; }
                break;
            case State.Recover:
                frame = 5;
                if (timer <= 0f) state = State.Chase;
                break;
            case State.Hurt:
                velocity = heading * 6f;
                tint = new Vector4(1f, 0.35f, 0.35f, 1f);
                frame = 5;
                if (timer <= 0f) state = State.Chase;
                break;
            case State.Dying:
                float k = Math.Clamp(timer / 0.35f, 0f, 1f);
                tint = new Vector4(0.6f, 0.9f, 1f, k);
                Entity.Scale = new Vector3(1f + (1f - k) * 0.4f, k * 0.7f + 0.3f, 1f);
                frame = 5;
                if (timer <= 0f) Entity.Destroy();
                break;
        }

        Entity.Velocity = new Vector3(velocity.X, velocity.Y, 0);
        if (MathF.Abs(velocity.X) > 0.2f && state != State.Hurt) Entity.FlipX = velocity.X < 0;
        else if (state is State.WindUp or State.Recover) Entity.FlipX = toPlayer.X < 0;
        if (frame < 0) Entity.Play(0, 4, 9);
        else Entity.Play(frame, 1, 0);
        World.SetColor(Entity, tint);
        // Flashing bright in the dark makes the warning easy to see.
        if (Entity.SpriteRenderer is SpriteRenderer body) body.Emissive = state == State.WindUp ? 1f : 0.55f;
        ShowHealth();
        World.SetOrder(Entity, World.Order(Position.Y - 0.6f));
    }
}
