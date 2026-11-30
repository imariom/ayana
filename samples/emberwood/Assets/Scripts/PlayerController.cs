using Ayana;
using System;
using System.Numerics;

/// <summary>The hero: eight-way movement (WASD / arrows / left stick), a sword swing (Space or J), health,
/// knockback and respawning. Frames in hero.png: 7 per facing (down, up, side): idle, walk x4, attack x2.</summary>
public class PlayerController : Behaviour
{
    public float Speed = 4.2f;
    public float AttackReach = 1.7f;
    public int MaxHealth = 5;

    const int Down = 0, Up = 1, Side = 2;
    const float AttackTime = 0.28f, AttackCooldown = 0.38f, InvulnerableTime = 1.1f;

    public int Health { get; private set; }
    Vector3 spawn;
    Vector2 facing = new(0, -1);
    int row = Down;
    float attackLeft, cooldown, invulnerable, knockLeft;
    Vector2 knock;
    Entity slash = Entity.None;
    GameManager game = null!;

    public override void OnStart()
    {
        game = World.Game();
        spawn = Position;
        Health = MaxHealth;
        if (Scene.Find("Slash") is Entity s) slash = s;
    }

    public override void OnUpdate(float dt)
    {
        if (!game.Playing) // the title screen or the pause menu
        {
            Entity.Velocity = Vector3.Zero;
            return;
        }
        var move = new Vector2(Input.Axis("horizontal"), Input.Axis("vertical"));
        if (move.LengthSquared() > 1f) move = Vector2.Normalize(move);

        attackLeft -= dt;
        cooldown -= dt;
        invulnerable -= dt;
        knockLeft -= dt;

        if (move.LengthSquared() > 0.01f && attackLeft <= 0f)
        {
            facing = Vector2.Normalize(move);
            row = MathF.Abs(move.X) > MathF.Abs(move.Y) ? Side : move.Y > 0 ? Up : Down;
            if (MathF.Abs(move.X) > 0.1f) Entity.FlipX = move.X < 0;
        }

        if (cooldown <= 0f && (Input.Pressed("space") || Input.Pressed("j"))) Swing();

        Vector2 velocity = attackLeft > 0f ? facing * 0.8f : move * Speed;
        if (knockLeft > 0f) velocity = knock;
        Entity.Velocity = new Vector3(velocity.X, velocity.Y, 0);

        Animate(move);
        World.SetOrder(Entity, World.Order(Position.Y - 0.65f));
        World.SetColor(Entity, invulnerable > 0f && (int)(invulnerable * 14) % 2 == 0
            ? new Vector4(1, 0.45f, 0.45f, 0.7f) : Vector4.One);
        UpdateSlash();
    }

    void Animate(Vector2 move)
    {
        int first = row * 7;
        if (attackLeft > 0f) Entity.Play(first + 5 + (attackLeft < AttackTime * 0.55f ? 1 : 0), 1, 0);
        else if (move.LengthSquared() > 0.01f) Entity.Play(first + 1, 4, 10);
        else Entity.Play(first, 1, 0);
    }

    void Swing()
    {
        attackLeft = AttackTime;
        cooldown = AttackCooldown;
        Audio.Play("Audio/slash.wav", 0.6f, 0.95f + (float)game.Random.NextDouble() * 0.1f);
        var at = new Vector2(Position.X, Position.Y - 0.2f);
        AimAt(at); // turn to the nearest wolf in reach, as top-down action games do
        foreach (WolfAI wolf in World.Wolves())
        {
            var to = new Vector2(wolf.Position.X, wolf.Position.Y - 0.2f) - at;
            float distance = to.Length();
            if (distance > AttackReach) continue;
            if (distance > 0.5f && Vector2.Dot(to / distance, facing) < 0.25f) continue; // behind us
            wolf.Hit(distance > 0.01f ? to / distance : facing);
        }
    }

    void AimAt(Vector2 at)
    {
        float best = AttackReach + 0.2f;
        Vector2 aim = Vector2.Zero;
        foreach (WolfAI wolf in World.Wolves())
        {
            var to = new Vector2(wolf.Position.X, wolf.Position.Y - 0.2f) - at;
            float distance = to.Length();
            if (distance < best && distance > 0.01f) { best = distance; aim = to / distance; }
        }
        if (aim == Vector2.Zero) return;
        facing = aim;
        row = MathF.Abs(aim.X) > MathF.Abs(aim.Y) ? Side : aim.Y > 0 ? Up : Down;
        if (MathF.Abs(aim.X) > 0.1f) Entity.FlipX = aim.X < 0;
    }

    void UpdateSlash()
    {
        if (slash.IsNone) return;
        bool on = attackLeft > 0.05f;
        slash.Active = on;
        if (!on) return;
        slash.Position = Position + new Vector3(facing.X * 0.3f, facing.Y * 0.3f - 0.2f, 0);
        slash.Rotation = MathF.Atan2(facing.Y, facing.X) * 180f / MathF.PI;
        World.SetFrame(slash, Math.Clamp((int)((AttackTime - attackLeft) / (AttackTime - 0.05f) * 3), 0, 2));
    }

    public void Hurt(Vector2 away)
    {
        if (invulnerable > 0f || game.Won) return;
        Health--;
        invulnerable = InvulnerableTime;
        knockLeft = 0.14f;
        knock = away * 8f;
        Audio.Play("Audio/hurt.wav", 0.7f);
        if (Health > 0) return;
        Health = MaxHealth;
        Position = spawn;
        Entity.Velocity = Vector3.Zero;
        knockLeft = 0f;
        invulnerable = 2f;
        game.Show("Fallen", 3f);
        foreach (WolfAI wolf in World.Wolves()) wolf.Calm();
        Engine.Print("The hero fell and woke in the village");
    }

    public void Heal() => Health = MaxHealth;
}
